#include "smokegpu/GpuSolver.h"

#include "FieldTexture.h"
#include "GlStateGuard.h"
#include "GridKernel.h"
#include "Multigrid.h"
#include "StageTimer.h"
#include "TemperatureProbes.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace smoke::gpu {

namespace {

// Values of the Byte texture `cells` (shaders/cells.glsl): CellType plus this bit.
constexpr std::uint8_t kMovingBit = 4;
constexpr std::uint8_t kGapBit    = 8;  // a narrow gap
// Values of the Byte texture `fillPass` (shaders/uncover_scalars.glsl).
constexpr std::uint8_t kNeverFilled = 254, kSolidNow = 255;
constexpr int          kFillPasses  = 4;  // as fillUncoveredCells on the CPU

constexpr std::uint8_t kSolid = static_cast<std::uint8_t>(CellType::Solid);
bool isSolid(std::uint8_t cell) { return (cell & 3) == kSolid; }

float fadeFactor(float dt, float rate) { return rate > 0.0f ? 1.0f / (1.0f + dt * rate) : 1.0f; }

constexpr float kFireHeight = 0.45f;  // FIRE_HEIGHT in shaders/source_shape.glsl
// The noise adds this much smoke. Measured without flow: 1.09 for radii of 5 to 12 cells with a soft rim of 0.7.
constexpr float kFireNoise  = 1.09f;

// Volume of the sphere with a soft rim over the volume of a fire, both weighted as in source_shape.glsl (noise:
// kFireNoise). The rates of a fire are multiplied by it, so it makes about as much smoke as the sphere.
float fireStrength(float softEdge) {
    constexpr int kSteps = 200;
    double sphere = 0.0, fire = 0.0;
    for (int n = 0; n < kSteps; ++n) {
        const double r = (n + 0.5) / kSteps, t = 1.0 - r, rim = softEdge > 0.0f ? std::min(1.0, t / double(softEdge)) : 1.0;
        sphere += rim * rim * (3.0 - 2.0 * rim) * r * r;
        fire += t * t * (3.0 - 2.0 * t) * t * t * (3.0 - 2.0 * t) * r * r;
    }
    return static_cast<float>(sphere / (fire * double(kFireHeight * kFireNoise)));
}

struct Fields {
    FieldTexture velocity, velocity0;  // u, v, w; "0" = the other copy (every pass reads one and writes the other)
    FieldTexture scalars, scalars0;    // density, temperature
    FieldTexture pressure, pressure0;
    FieldTexture divergence, vorticity;
    FieldTexture cells;     // obstacles, one byte per cell
    FieldTexture drawing;   // density without the ghost layer
    FieldTexture fillPass;  // work space of fillUncovered, made when an obstacle moves for the first time

    void allocate(const GridSize& g) {
        for (FieldTexture* f : {&velocity, &velocity0}) f->allocate(g, CellFormat::RGBA);
        for (FieldTexture* f : {&scalars, &scalars0}) f->allocate(g, CellFormat::RG);
        for (FieldTexture* f : {&pressure, &pressure0, &divergence, &vorticity}) f->allocate(g, CellFormat::R);
        cells.allocate(g, CellFormat::Byte);
        drawing.allocateForDrawing(g);
    }
};

// The colour of the smoke (D32), only while SourceColours is on.
struct Colour {
    FieldTexture tint, tint0;  // colour * amount, amount (shaders/colour_sources.glsl)
    FieldTexture drawing;      // tint without the ghost layer

    explicit Colour(const GridSize& g) {
        tint.allocate(g, CellFormat::RGBA);
        tint0.allocate(g, CellFormat::RGBA);
        drawing.allocateForDrawing(g, CellFormat::HalfRGBA);
    }
};

// Red-black SOR in packed storage (shaders/sor_layout.glsl): [0] = red, [1] = black, four cells in one RGBA texel.
struct PackedSor {
    FieldTexture p[2], second[2];
    FieldTexture rhs[2], walls[2];
    bool wallsDirty = true;

    static bool fits(const GridSize& g) { return g.nx >= 3 && g.nz >= 7; }
    explicit PackedSor(const GridSize& g) {
        // (nx + 2) / 2 and (nz + 2) / 4 texels, rounded up; allocate() adds 2 to every size.
        const GridSize size{(g.nx + 3) / 2 - 2, g.ny, (g.nz + 5) / 4 - 2};
        for (int q : {0, 1}) {
            for (FieldTexture* f : {&p[q], &second[q], &rhs[q]}) f->allocate(size, CellFormat::RGBA);
            walls[q].allocate(size, CellFormat::HalfRGBA);  // whole numbers up to 127
        }
    }
};

// The passes that write the velocity of the solid cells (shaders/solid_rule.glsl).
struct WallKernels {
    GridKernel confinement, enforce, advectVelocity, gradient;

    WallKernels(GpuPath path, bool cornersByAxis) {
        const auto load = [&](GridKernel& kernel, const char* file) {
            std::string error;
            if (!kernel.load(file, path, CellFormat::RGBA, error, cornersByAxis ? "CORNERS_BY_AXIS" : nullptr)) throw std::runtime_error("GpuSolver: " + error);
        };
        load(confinement, "confinement_solids.glsl");
        load(enforce, "solid_velocity.glsl");
        load(advectVelocity, "advect_velocity_solids.glsl");
        load(gradient, "gradient_solids.glsl");
    }
};

struct Kernels {
    GridKernel sorPack, sorWalls, sorSweep, sorUnpack, sources, forces, vorticity, confinement, advectVelocity, divergence, pressure,
        extendPressure, gradient, extendScalars, advectScalars, uncoverScalars, uncoverVelocity, drawing,
        colourSources, extendColour, advectColour, uncoverColour, colourDrawing, copyRG, copyRGBA;

    explicit Kernels(GpuPath path) {
        const auto load = [&](GridKernel& kernel, const char* file, CellFormat output) {
            std::string error;
            if (!kernel.load(file, path, output, error)) throw std::runtime_error("GpuSolver: " + error);
        };
        load(sources, "sources.glsl", CellFormat::RG);
        load(forces, "forces.glsl", CellFormat::RGBA);
        load(vorticity, "vorticity.glsl", CellFormat::R);
        load(confinement, "confinement.glsl", CellFormat::RGBA);
        load(advectVelocity, "advect_velocity.glsl", CellFormat::RGBA);
        load(divergence, "divergence.glsl", CellFormat::R);
        load(pressure, "pressure.glsl", CellFormat::R);
        load(sorPack, "sor_pack.glsl", CellFormat::RGBA);
        load(sorWalls, "sor_walls.glsl", CellFormat::HalfRGBA);
        load(sorSweep, "sor_sweep.glsl", CellFormat::RGBA);
        load(sorUnpack, "sor_unpack.glsl", CellFormat::R);
        load(extendPressure, "extend_into_solids.glsl", CellFormat::R);
        load(gradient, "gradient.glsl", CellFormat::RGBA);
        load(extendScalars, "extend_into_solids.glsl", CellFormat::RG);
        load(advectScalars, "advect_scalars.glsl", CellFormat::RG);
        load(uncoverScalars, "uncover_scalars.glsl", CellFormat::RG);
        load(uncoverVelocity, "uncover_velocity.glsl", CellFormat::RGBA);
        load(drawing, "display.glsl", CellFormat::R);
        load(colourSources, "colour_sources.glsl", CellFormat::RGBA);
        load(extendColour, "extend_into_solids.glsl", CellFormat::RGBA);
        load(advectColour, "advect_colour.glsl", CellFormat::RGBA);
        load(uncoverColour, "uncover_scalars.glsl", CellFormat::RGBA);
        load(colourDrawing, "display.glsl", CellFormat::HalfRGBA);
        load(copyRG, "copy.glsl", CellFormat::RG);
        load(copyRGBA, "copy.glsl", CellFormat::RGBA);
    }
};

GpuPath checkedPath(GpuPath path) {
    if (!pathSupported(path))
        throw std::runtime_error(std::string("GpuSolver: the current OpenGL context cannot run the ") +
                                 pathName(path) + " path");
    return path;
}

} // namespace

struct GpuSolver::Impl {
    GpuPath     path;
    GridSize    grid;
    SmokeParams params;
    long long   steps  = 0;
    float       lastDt = 0.0f;
    Kernels     kernels;
    WallKernels             wallKernels;
    std::unique_ptr<WallKernels> cornerKernels;  // made when cornersByAxis is switched on for the first time
    StageTimer  timer;
    std::unique_ptr<Fields> f;

    PressureSettings           pressureSettings;
    std::unique_ptr<PackedSor> packed;                  // created when it is used for the first time
    std::unique_ptr<Multigrid> multigrid;               // created when it is used for the first time
    bool                       multigridDirty = true;   // the grid or the obstacles changed since build()

    SourceShape             sourceShape = SourceShape::Sphere;
    double                  time        = 0.0;  // simulated seconds
    SourceColours           sourceColours;
    std::unique_ptr<Colour> colour;  // null while sourceColours is off

    // Obstacles. Empty when there are none.
    std::vector<std::uint8_t> cells;
    std::vector<std::uint8_t> fillPass;  // work space of fillUncovered
    bool  byRegion            = true;
    bool  fused               = true;
    bool  cornersByAxis       = false;
    float bodyVelocity[3]     = {0.0f, 0.0f, 0.0f};
    bool  moves               = false;
    Gap   gap;
    FanJet fanJet;
    std::vector<DuctAir>        ducts;
    TemperatureProbes           probes;
    std::unique_ptr<GridKernel> ductForces, ductCalm, ductCooling;  // forces.glsl with DUCTS, vorticity.glsl with NOTHING, duct_cooling.glsl; made when there are ducts for the first time
    bool  hasGaps             = false;  // some cell has kGapBit
    float porousDrag          = 0.0f;
    float porousDensityFilter = 0.0f;
    float outflowRate         = 0.0f;

    mutable bool               drawingDirty = true;
    mutable std::vector<float> hostDensity;  // target of the density() copy

    Impl(const GridSize& g, const SmokeParams& p, GpuPath wanted)
        : path(checkedPath(wanted)), grid(g), params(p), kernels(wanted), wallKernels(wanted, false) {}

    const WallKernels& walls() const { return cornersByAxis ? *cornerKernels : wallKernels; }

    bool hasObstacles() const { return !cells.empty(); }

    // Every pass writes the second copy of a field, ghost layer included, and then the copies change places.
    static void runInto(const GridKernel& kernel, FieldTexture& field, FieldTexture& second) {
        kernel.run(second, CellBox::all(second));
        field.swap(second);
    }

    // The same for a box only: the rest of the second copy is older, so the box is copied back instead.
    void runInto(const GridKernel& kernel, FieldTexture& field, FieldTexture& second, const CellBox& box) const {
        if (box.nx == field.sizeX() && box.ny == field.sizeY() && box.nz == field.sizeZ()) return runInto(kernel, field, second);
        kernel.run(second, box);
        const GridKernel& copy = field.format() == CellFormat::RG ? kernels.copyRG : kernels.copyRGBA;
        copy.use();
        copy.setInput("source", 0, second);
        copy.run(field, box);
    }

    void prepareColour() {
        if (!sourceColours.enabled) colour.reset();
        else if (!colour) colour = std::make_unique<Colour>(grid);  // smoke that is already there has no own colour
    }

    void addSources(float dt, bool withSources) { addSources(dt, withSources, CellBox::all(f->scalars)); }

    void addSources(float dt, bool withSources, const CellBox& box) {
        float sphere[kMaxSources * 4], rate[kMaxSources * 4], rgb[kMaxSources * 4];
        int   count = 0;
        const auto add = [&](const SmokeSource& s, std::size_t index) {
            const float radius = s.radius * static_cast<float>(grid.nx);
            if (radius <= 0.0f || count == kMaxSources) return;
            // The box spans [0.5, n + 0.5] in cell coordinates (Solver/src/stages/Sources.cpp).
            float* const a = sphere + 4 * count;
            float* const b = rate + 4 * count;
            a[0] = 0.5f + s.x * static_cast<float>(grid.nx);
            a[1] = 0.5f + s.y * static_cast<float>(grid.ny);
            a[2] = 0.5f + s.z * static_cast<float>(grid.nz);
            a[3] = radius;
            const float soft = std::min(1.0f, s.softEdge);
            const float strength = sourceShape == SourceShape::Fire ? fireStrength(soft) : 1.0f;
            b[0] = dt * s.densityRate * strength;
            b[1] = dt * s.temperatureRate * strength;
            b[2] = radius * (1.0f - soft);
            b[3] = soft > 0.0f ? 1.0f : 0.0f;
            std::copy_n(sourceColours.rgb[index].data(), 3, rgb + 4 * count);
            rgb[4 * count + 3] = 1.0f;
            ++count;
        };
        if (withSources) {
            add(params.source, 0);
            for (std::size_t n = 0; n < params.extraSources.size() && static_cast<int>(n) < params.extraSourceCount; ++n)
                add(params.extraSources[n], n + 1);
        }
        const GridKernel& k = kernels.sources;
        k.use();
        k.setInput("scalars", 0, f->scalars);
        k.setInput("cells", 1, f->cells);
        k.set("ambientTemp", params.ambientTemp);
        k.set("fireShape", sourceShape == SourceShape::Fire);
        k.set("fireTime", static_cast<float>(time));
        k.set("sourceCount", count);
        k.set4Array("sourceSphere[0]", count, sphere);
        k.set4Array("sourceRate[0]", count, rate);
        runInto(k, f->scalars, f->scalars0, box);
        if (!colour) return;
        const GridKernel& c = kernels.colourSources;
        c.use();
        c.setInput("tint", 0, colour->tint);
        c.setInput("cells", 1, f->cells);
        c.set("fireShape", sourceShape == SourceShape::Fire);
        c.set("fireTime", static_cast<float>(time));
        c.set("sourceCount", count);
        c.set4Array("sourceSphere[0]", count, sphere);
        c.set4Array("sourceRate[0]", count, rate);
        c.set4Array("sourceColour[0]", count, rgb);
        runInto(c, colour->tint, colour->tint0, box);
    }

    // forces.glsl with the ducts, and their uniforms.
    const GridKernel& useDuctForces() {
        if (!ductForces) {
            auto        kernel = std::make_unique<GridKernel>(), calm = std::make_unique<GridKernel>(), cooling = std::make_unique<GridKernel>();
            std::string error;
            if (!kernel->load("forces.glsl", path, CellFormat::RGBA, error, "DUCTS") || !calm->load("vorticity.glsl", path, CellFormat::R, error, "NOTHING") ||
                !cooling->load("duct_cooling.glsl", path, CellFormat::RG, error))
                throw std::runtime_error("GpuSolver: " + error);
            ductForces = std::move(kernel);
            ductCalm   = std::move(calm);
            ductCooling = std::move(cooling);
        }
        float first[kMaxDucts * 4], last[kMaxDucts * 4], fan[kMaxDucts * 4], flowAt[4] = {};
        static_assert(kMaxDucts == 4);  // ductFlowAt is one vec4
        const int count = std::min(static_cast<int>(ducts.size()), kMaxDucts);
        for (int n = 0; n < count; ++n) {
            const DuctAir& d = ducts[static_cast<std::size_t>(n)];
            for (std::size_t a = 0; a < 3; ++a) {
                first[4 * static_cast<std::size_t>(n) + a] = static_cast<float>(d.first[a]);
                last[4 * static_cast<std::size_t>(n) + a]  = static_cast<float>(d.last[a]);
            }
            first[4 * n + 3] = d.diameter;
            flowAt[n]        = static_cast<float>(d.flowAt);
            last[4 * n + 3]  = d.roughness;
            const float h      = d.cellSize;
            const float area   = h * h * static_cast<float>((d.last[1] - d.first[1] + 1) * (d.last[2] - d.first[2] + 1));
            const float length = h * static_cast<float>(std::max(1, d.fanLast - d.fanFirst + 1));
            const float values[4] = {static_cast<float>(d.fanFirst), static_cast<float>(d.fanLast), d.fanPressure / (kAirDensity * length),
                                     d.fanDirection * d.fanFlow / area};
            std::copy_n(values, 4, fan + 4 * n);
        }
        const GridKernel& k = *ductForces;
        k.use();
        k.set("ductCount", count);
        k.set("ductCell", ducts.front().cellSize);
        k.set("ductViscosity", kAirViscosity);
        k.set4Array("ductFirst[0]", count, first);
        k.set4Array("ductLast[0]", count, last);
        k.set4Array("ductFan[0]", count, fan);
        k.set4Array("ductFlowAt", 1, flowAt);
        return k;
    }

    void applyForces(float dt) {
        float centre[kMaxFans * 4], axis[kMaxFans * 4], blow[kMaxFans * 4];
        int   count = 0;
        for (int n = 0; n < params.fanCount && n < kMaxFans; ++n) {
            const SmokeFan& fan = params.fans[static_cast<std::size_t>(n)];
            const float len    = std::sqrt(fan.dirX * fan.dirX + fan.dirY * fan.dirY + fan.dirZ * fan.dirZ);
            const float radius = fan.radius * static_cast<float>(grid.nx);
            const float reach  = fan.reach * static_cast<float>(grid.nx);
            if (fan.speed == 0.0f || fan.response <= 0.0f || len == 0.0f || radius <= 0.0f || reach <= 0.0f) continue;
            const float values[3][4] = {
                {0.5f + fan.x * static_cast<float>(grid.nx), 0.5f + fan.y * static_cast<float>(grid.ny),
                 0.5f + fan.z * static_cast<float>(grid.nz), radius},
                {fan.dirX / len, fan.dirY / len, fan.dirZ / len, reach},
                {fan.speed, std::min(1.0f, dt * fan.response), std::max(0.0f, fan.spread),
                 fan.blockedBySolids && hasObstacles() ? 1.0f : 0.0f}};
            std::copy_n(values[0], 4, centre + 4 * count);
            std::copy_n(values[1], 4, axis + 4 * count);
            std::copy_n(values[2], 4, blow + 4 * count);
            ++count;
        }
        const GridKernel& k = ducts.empty() ? kernels.forces : useDuctForces();
        k.use();
        k.setInput("velocity", 0, f->velocity);
        k.setInput("scalars", 1, f->scalars);
        k.setInput("cells", 2, f->cells);
        k.set("dt", dt);
        k.set("buoyancyAlpha", params.buoyancyAlpha);
        k.set("buoyancyBeta", params.buoyancyBeta);
        k.set("ambientTemp", params.ambientTemp);
        k.set("fanCount", count);
        k.set("fanSeenFromMiddle", fanJet.seenFromMiddle);
        k.set("fanRimBoost", std::max(0.0f, fanJet.rimBoost));
        k.set4Array("fanCentre[0]", count, centre);
        k.set4Array("fanAxis[0]", count, axis);
        k.set4Array("fanBlow[0]", count, blow);
        runInto(k, f->velocity, f->velocity0);

        if (params.vorticityEps > 0.0f) {
            kernels.vorticity.use();
            kernels.vorticity.setInput("velocity", 0, f->velocity);
            kernels.vorticity.run(f->vorticity, CellBox::all(f->vorticity));
            // No confinement in the ducts: it would push along them as well, and the friction formula already holds for swirling air.
            // The walls (one cell around) too, because confinement looks at the neighbours.
            for (std::size_t n = 0; n < ducts.size() && n < static_cast<std::size_t>(kMaxDucts); ++n) {
                const DuctAir& d = ducts[n];
                ductCalm->use();
                ductCalm->run(f->vorticity, CellBox{d.first[0] - 1, d.first[1] - 1, d.first[2] - 1, d.last[0] - d.first[0] + 3, d.last[1] - d.first[1] + 3, d.last[2] - d.first[2] + 3});
            }
            const bool        withSolids = fused && hasObstacles();
            const GridKernel& c          = withSolids ? walls().confinement : kernels.confinement;
            c.use();
            c.setInput("velocity", 0, f->velocity);
            c.setInput("magnitude", 1, f->vorticity);
            c.set("epsilonDt", params.vorticityEps * dt);
            if (withSolids) {
                c.setInput("cells", 2, f->cells);
                c.set("dragFactor", fadeFactor(dt, porousDrag));
                c.set3("bodyVelocity", bodyVelocity);
            }
            runInto(c, f->velocity, f->velocity0);
            if (withSolids) return;
        }
        enforceSolidVelocity(fadeFactor(dt, porousDrag));
    }

    void enforceSolidVelocity(float dragFactor) { enforceSolidVelocity(dragFactor, CellBox::all(f->velocity)); }

    void enforceSolidVelocity(float dragFactor, const CellBox& box) {
        if (!hasObstacles()) return;
        const GridKernel& k = walls().enforce;
        k.use();
        k.setInput("velocity", 0, f->velocity);
        k.setInput("cells", 1, f->cells);
        k.set("dragFactor", dragFactor);
        k.set3("bodyVelocity", bodyVelocity);
        runInto(k, f->velocity, f->velocity0, box);
    }

    void advectVelocity(float dt) {
        const bool        withSolids = fused && hasObstacles();
        const GridKernel& k          = withSolids ? walls().advectVelocity : kernels.advectVelocity;
        k.use();
        k.setInput("velocity", 0, f->velocity);
        k.set("dt", dt);
        if (withSolids) {
            k.setInput("cells", 1, f->cells);
            k.set3("bodyVelocity", bodyVelocity);
        }
        runInto(k, f->velocity, f->velocity0);
        if (!withSolids) enforceSolidVelocity(1.0f);
    }

    void extendIntoSolids(const GridKernel& k, FieldTexture& field, FieldTexture& second, bool refreshGhost) {
        k.use();
        k.setInput("field", 0, field);
        k.setInput("cells", 1, f->cells);
        k.set("refreshGhost", refreshGhost);
        runInto(k, field, second);
    }

    void extendPressure() {
        if (hasObstacles()) extendIntoSolids(kernels.extendPressure, f->pressure, f->pressure0, true);
    }

    void pressureSweep(int sweepColour, float omega, bool skipSolids) {
        const GridKernel& k = kernels.pressure;
        k.use();
        k.setInput("pressure", 0, f->pressure);
        k.setInput("divergence", 1, f->divergence);
        k.setInput("cells", 2, f->cells);
        k.set("colour", sweepColour);
        k.set("omega", omega);
        k.set("skipSolids", skipSolids && hasObstacles());
        runInto(k, f->pressure, f->pressure0);
    }

    void redBlackIterations(int count, float omega, bool skipSolids) {
        for (int it = 0; it < count; ++it) {
            pressureSweep(0, omega, skipSolids);
            pressureSweep(1, omega, skipSolids);
            extendPressure();
        }
    }

    // The same iterations in packed storage (D36).
    void packedRedBlackIterations(int count, float omega, bool skipSolids) {
        if (count <= 0) return;
        if (!packed) packed = std::make_unique<PackedSor>(grid);
        PackedSor& s = *packed;
        const auto forBoth = [&](const GridKernel& k, FieldTexture(&out)[2]) {
            for (int q : {0, 1}) {
                k.set("colour", q);
                k.run(out[q], CellBox::all(out[q]), &grid);
            }
        };
        if (hasObstacles() && s.wallsDirty) {
            kernels.sorWalls.use();
            kernels.sorWalls.setInput("cells", 0, f->cells);
            forBoth(kernels.sorWalls, s.walls);
            s.wallsDirty = false;
        }
        kernels.sorPack.use();
        kernels.sorPack.setInput("field", 0, f->pressure);
        forBoth(kernels.sorPack, s.p);
        kernels.sorPack.setInput("field", 0, f->divergence);
        forBoth(kernels.sorPack, s.rhs);

        const GridKernel& k = kernels.sorSweep;
        k.use();
        k.set("omega", omega);
        k.set("skipSolids", skipSolids);
        k.set("obstacles", hasObstacles());
        const CellBox box{0, 1, 0, s.p[0].sizeX(), grid.ny, s.p[0].sizeZ()};
        for (int it = 0; it < count; ++it) {
            k.set("extendRed", it > 0);
            for (int q : {0, 1}) {
                k.setInput("own", 0, s.p[q]);
                k.setInput("other", 1, s.p[1 - q]);
                k.setInput("rhs", 2, s.rhs[q]);
                k.setInput("walls", 3, s.walls[q]);
                k.set("colour", q);
                k.run(s.second[q], box, &grid);
                s.p[q].swap(s.second[q]);
            }
        }
        const GridKernel& back = kernels.sorUnpack;
        back.use();
        back.setInput("red", 0, s.p[0]);
        back.setInput("black", 1, s.p[1]);
        back.setInput("cells", 2, f->cells);
        back.set("obstacles", hasObstacles());
        runInto(back, f->pressure, f->pressure0);
    }

    Multigrid& readyMultigrid() {
        if (!multigrid) multigrid = std::make_unique<Multigrid>(path);
        if (multigridDirty) multigrid->build(grid, f->cells);
        multigridDirty = false;
        return *multigrid;
    }

    void solvePressure(const SmokeParams& p, const PressureSettings& settings) {
        if (!p.warmStartPressure) f->pressure.fill(0.0f);
        if (settings.method == PressureMethod::Multigrid) {
            Multigrid& mg = readyMultigrid();
            for (int n = 0; n < settings.cycles; ++n) mg.cycle(f->pressure, f->pressure0, f->divergence, settings);
            extendPressure();  // the gradient reads the solid cells too
            return;
        }
        if (p.pressureSolver == PressureSolver::RedBlackGaussSeidel) {
            if (settings.packedSor && PackedSor::fits(grid))
                packedRedBlackIterations(p.jacobiIterations, p.sorOmega, settings.sorSkipsSolids);
            else
                redBlackIterations(p.jacobiIterations, p.sorOmega, settings.sorSkipsSolids);
            return;
        }
        for (int it = 0; it < p.jacobiIterations; ++it) {
            pressureSweep(-1, 1.0f, false);
            extendPressure();
        }
    }

    void computeDivergence() {
        kernels.divergence.use();
        kernels.divergence.setInput("velocity", 0, f->velocity);
        kernels.divergence.run(f->divergence, CellBox::all(f->divergence));
    }

    void subtractGradient() {
        const bool        withSolids = fused && hasObstacles();
        const GridKernel& k          = withSolids ? walls().gradient : kernels.gradient;
        k.use();
        k.setInput("velocity", 0, f->velocity);
        k.setInput("pressure", 1, f->pressure);
        if (withSolids) {
            k.setInput("cells", 2, f->cells);
            k.set3("bodyVelocity", bodyVelocity);
        }
        runInto(k, f->velocity, f->velocity0);
        if (!withSolids) enforceSolidVelocity(1.0f);
    }

    void setGaps(const GridKernel& k) const {
        k.set("hasGaps", hasGaps);
        k.set("gapShare", std::clamp(gap.share, 0.0f, 1.0f));
        k.set("gapNeutralLow", gap.neutralLow);
        k.set("gapNeutralHigh", gap.neutralHigh);
        k.set("gapDensityLift", params.buoyancyAlpha);
        k.set("gapTemperatureLift", params.buoyancyBeta);
    }

    // After applyForces, which makes the kernel.
    void coolDucts(float dt) {
        for (std::size_t n = 0; n < ducts.size() && n < static_cast<std::size_t>(kMaxDucts); ++n) {
            const DuctAir&    d = ducts[n];
            const GridKernel& k = *ductCooling;
            k.use();
            k.setInput("scalars", 0, f->scalars);
            k.setInput("velocity", 1, f->velocity);
            k.setInput("cells", 2, f->cells);
            k.set("dt", dt);
            k.set("ambientTemp", params.ambientTemp);
            k.set("reynoldsPerSpeed", d.cellSize * d.diameter / kAirViscosity);
            k.set("coolingScale", 4.0f * 0.023f * std::pow(kAirPrandtl, 0.3f) * kAirConductivity / (kAirDensity * kAirHeat * d.diameter * d.diameter));
            runInto(k, f->scalars, f->scalars0, CellBox{d.first[0], d.first[1], d.first[2], d.last[0] - d.first[0] + 1, d.last[1] - d.first[1] + 1, d.last[2] - d.first[2] + 1});
        }
    }

    void advectScalars(float dt) {
        if (hasObstacles()) extendIntoSolids(kernels.extendScalars, f->scalars, f->scalars0, false);
        const GridKernel& k = kernels.advectScalars;
        k.use();
        k.setInput("scalars", 0, f->scalars);
        k.setInput("velocity", 1, f->velocity);
        k.setInput("cells", 2, f->cells);
        k.set("dt", dt);
        k.set("ambientTemp", params.ambientTemp);
        k.set("fade", params.fadeRate > 0.0f);
        k.set("fadeFactor", fadeFactor(dt, params.fadeRate));
        k.set("fadeFloor", params.fadeFloor);
        k.set("filterFactor", fadeFactor(dt, porousDensityFilter));
        k.set("outflowFactor", fadeFactor(dt, outflowRate));
        setGaps(k);
        runInto(k, f->scalars, f->scalars0);
        if (!colour) return;
        if (hasObstacles()) extendIntoSolids(kernels.extendColour, colour->tint, colour->tint0, false);
        const GridKernel& c = kernels.advectColour;
        c.use();
        c.setInput("tint", 0, colour->tint);
        c.setInput("velocity", 1, f->velocity);
        c.setInput("cells", 2, f->cells);
        c.set("dt", dt);
        c.set("fade", params.fadeRate > 0.0f);
        c.set("fadeFactor", fadeFactor(dt, params.fadeRate));
        c.set("fadeFloor", params.fadeFloor);
        c.set("filterFactor", fadeFactor(dt, porousDensityFilter));
        c.set("outflowFactor", fadeFactor(dt, outflowRate));
        setGaps(c);
        c.setInput("scalars", 3, f->scalars0);  // runInto has swapped them: the values before this step
        runInto(c, colour->tint, colour->tint0);
    }

    std::size_t cellIndex(int i, int j, int k) const {
        const auto sx = static_cast<std::size_t>(grid.nx + 2), sy = static_cast<std::size_t>(grid.ny + 2);
        return static_cast<std::size_t>(i) + sx * (static_cast<std::size_t>(j) + sy * static_cast<std::size_t>(k));
    }

    // D23, fillUncoveredCells on the CPU: which cell gets its value in which pass depends only on the old and the
    // new cells, so that is worked out here; the values themselves stay on the GPU.
    void fillUncovered(const std::vector<std::uint8_t>& before, const std::vector<std::uint8_t>& after,
                       const float oldBodyVelocity[3], const CellBox& box) {
        fillPass.resize(after.size());  // only the values in the box are used
        struct Cell { int i, j, k; };
        std::vector<Cell> open, rest;
        for (int k = box.z; k < box.z + box.nz; ++k)
            for (int j = box.y; j < box.y + box.ny; ++j)
                for (int i = box.x; i < box.x + box.nx; ++i) {
                    const std::size_t c = cellIndex(i, j, k);
                    fillPass[c] = 0;  // the ghost layer too: it is never solid
                    if (isSolid(after[c])) {
                        fillPass[c] = kSolidNow;
                    } else if (isSolid(before[c])) {
                        fillPass[c] = kNeverFilled;
                        open.push_back({i, j, k});
                    }
                }
        if (open.empty()) return;
        int passes = 0;
        for (int pass = 1; pass <= kFillPasses && !open.empty(); ++pass) {
            rest.clear();
            for (const Cell& c : open) {
                const auto known = [&](int i, int j, int k) {
                    return i >= 1 && j >= 1 && k >= 1 && i <= grid.nx && j <= grid.ny && k <= grid.nz &&
                           fillPass[cellIndex(i, j, k)] < pass;
                };
                if (known(c.i - 1, c.j, c.k) || known(c.i + 1, c.j, c.k) || known(c.i, c.j - 1, c.k) ||
                    known(c.i, c.j + 1, c.k) || known(c.i, c.j, c.k - 1) || known(c.i, c.j, c.k + 1)) {
                    fillPass[cellIndex(c.i, c.j, c.k)] = static_cast<std::uint8_t>(pass);
                    passes = pass;
                } else {
                    rest.push_back(c);
                }
            }
            open.swap(rest);
        }
        FieldTexture& passTexture = f->fillPass;
        if (!passTexture.id()) passTexture.allocate(grid, CellFormat::Byte);
        passTexture.uploadBytes(fillPass, box);

        const GridKernel& v = kernels.uncoverVelocity;
        v.use();
        v.setInput("velocity", 0, f->velocity);
        v.setInput("fillPass", 1, passTexture);
        v.set3("bodyVelocity", oldBodyVelocity);
        runInto(v, f->velocity, f->velocity0, box);
        const auto fill = [&](const GridKernel& s, FieldTexture& field, FieldTexture& second) {
            for (int pass = 1; pass <= passes; ++pass) {
                s.use();
                s.setInput("scalars", 0, field);
                s.setInput("fillPass", 1, passTexture);
                s.setUnsigned("currentPass", static_cast<unsigned>(pass));
                runInto(s, field, second, box);
            }
        };
        fill(kernels.uncoverScalars, f->scalars, f->scalars0);
        if (colour) fill(kernels.uncoverColour, colour->tint, colour->tint0);
    }

    void updateDrawing() const {
        if (!drawingDirty) return;
        const GlStateGuard guard;
        kernels.drawing.use();
        kernels.drawing.setInput("field", 0, f->scalars);
        kernels.drawing.run(f->drawing, CellBox::all(f->drawing));
        if (colour) {
            kernels.colourDrawing.use();
            kernels.colourDrawing.setInput("field", 0, colour->tint);
            kernels.colourDrawing.run(colour->drawing, CellBox::all(colour->drawing));
        }
        drawingDirty = false;
    }
};

GpuSolver::GpuSolver(const GridSize& grid, const SmokeParams& params) : GpuSolver(grid, params, bestPath()) {}

GpuSolver::GpuSolver(const GridSize& grid, const SmokeParams& params, GpuPath path)
    : impl_(std::make_unique<Impl>(grid, params, path)) {
    resize(grid);
}

GpuSolver::~GpuSolver() = default;

// Same order as the CPU step (Solver/src/SmokeSolver.cpp, runStep).
void GpuSolver::step(float dt) {
    Impl& s = *impl_;
    const GlStateGuard guard;
    const bool multigrid = s.pressureSettings.method == PressureMethod::Multigrid;
    s.timer.beginStep(multigrid ? s.pressureSettings.cycles : s.params.jacobiIterations);
    const auto timed = [&](StageTimer::Part part, auto&& work) {
        s.timer.begin(part);
        work();
        s.timer.end(part);
    };
    s.prepareColour();
    timed(StageTimer::Sources, [&] { s.addSources(dt, true); });
    timed(StageTimer::Forces, [&] { s.applyForces(dt); });
    timed(StageTimer::AdvectVelocity, [&] { s.advectVelocity(dt); });
    timed(StageTimer::Divergence, [&] { s.computeDivergence(); });
    timed(StageTimer::Pressure, [&] { s.solvePressure(s.params, s.pressureSettings); });
    timed(StageTimer::Gradient, [&] { s.subtractGradient(); });
    timed(StageTimer::AdvectScalars, [&] {
        s.advectScalars(dt);
        s.coolDucts(dt);
    });
    s.timer.endStep();
    s.probes.update(s.f->scalars, s.f->velocity, s.ducts);

    s.drawingDirty = true;
    s.lastDt       = dt;
    s.time += double(dt);
    ++s.steps;
}

void GpuSolver::finish() const { glFinish(); }

void GpuSolver::reset() {
    Impl& s = *impl_;
    const GlStateGuard guard;
    for (FieldTexture* f : {&s.f->velocity, &s.f->velocity0, &s.f->scalars, &s.f->scalars0, &s.f->pressure,
                            &s.f->pressure0, &s.f->divergence, &s.f->vorticity})
        f->fill(0.0f);
    if (s.colour) s.colour->tint.fill(0.0f);  // tint0 is written before it is read
    s.timer.clear();
    s.probes.forget();
    s.steps        = 0;
    s.time         = 0.0;
    s.lastDt       = 0.0f;
    s.drawingDirty = true;
}

void GpuSolver::resize(const GridSize& newSize) {
    if (!newSize.valid()) throw std::invalid_argument("GpuSolver: invalid grid size");
    Impl& s = *impl_;
    const GlStateGuard guard;
    // The new fields are complete before the old ones go, so a failed resize leaves the solver as it was.
    auto fields = std::make_unique<Fields>();
    fields->allocate(newSize);  // also sets them to zero
    s.f    = std::move(fields);
    s.colour.reset();  // the next step makes it again
    s.packed.reset();
    s.grid = newSize;
    s.multigridDirty = true;
    clearObstacles();  // they described the old grid
    s.probes.set({});
    s.timer.clear();
    s.steps        = 0;
    s.time         = 0.0;
    s.lastDt       = 0.0f;
    s.drawingDirty = true;
}

GpuPath            GpuSolver::path() const { return impl_->path; }
const GridSize&    GpuSolver::gridSize() const { return impl_->grid; }
SmokeParams&       GpuSolver::params() { return impl_->params; }
const SmokeParams& GpuSolver::params() const { return impl_->params; }
long long          GpuSolver::stepCount() const { return impl_->steps; }
bool               GpuSolver::hasObstacles() const { return impl_->hasObstacles(); }
PressureSettings&       GpuSolver::pressure() { return impl_->pressureSettings; }
const PressureSettings& GpuSolver::pressure() const { return impl_->pressureSettings; }

SourceColours&          GpuSolver::sourceColours() { return impl_->sourceColours; }
const SourceColours&    GpuSolver::sourceColours() const { return impl_->sourceColours; }

SourceShape&            GpuSolver::sourceShape() { return impl_->sourceShape; }
Gap&                    GpuSolver::gap() { return impl_->gap; }
FanJet&                 GpuSolver::fanJet() { return impl_->fanJet; }
std::vector<DuctAir>&   GpuSolver::ducts() { return impl_->ducts; }

PressureMeasurement GpuSolver::measurePressure(const SmokeParams& params, const PressureSettings& settings) {
    Impl& s = *impl_;
    const GlStateGuard guard;
    Multigrid& mg = s.readyMultigrid();  // also for the residual of the other methods
    std::vector<float> saved, r;
    s.f->pressure.download(saved);

    SmokeParams fromZero       = params;
    fromZero.warmStartPressure = false;
    PressureMeasurement m;
    glFinish();
    const auto start = std::chrono::steady_clock::now();
    s.solvePressure(fromZero, settings);
    glFinish();
    m.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

    const bool own = settings.method == PressureMethod::Multigrid;
    mg.residual(s.f->pressure, s.f->divergence, s.f->cells, own).download(r);
    double    sum = 0.0;
    long long air = 0;
    for (int k = 1; k <= s.grid.nz; ++k)
        for (int j = 1; j <= s.grid.ny; ++j)
            for (int i = 1; i <= s.grid.nx; ++i) {
                const std::size_t c = s.cellIndex(i, j, k);
                if (s.hasObstacles() && isSolid(s.cells[c])) continue;
                sum += double(r[c]) * r[c];
                m.maxResidual = std::max(m.maxResidual, std::fabs(double(r[c])));
                ++air;
            }
    m.rmsResidual = air ? std::sqrt(sum / double(air)) : 0.0;
    s.f->pressure.upload(saved);
    return m;
}

const StepTimings& GpuSolver::lastTimings() const { return impl_->timer.latest(); }

void GpuSolver::setStageTiming(StageTiming mode) { impl_->timer.mode = mode; }

bool GpuSolver::setObstacles(const ObstacleGrid& grid) {
    Impl& s = *impl_;
    if (!(grid.size() == s.grid)) return false;

    std::vector<std::uint8_t> next(static_cast<std::size_t>(s.f->cells.cells()), 0);  // the ghost layer stays Fluid
    bool any = false, moves = false, gaps = false;
    // The box around every cell that is not what it was, or that moves: a moving cell has a new velocity.
    int  lo[3] = {s.grid.nx, s.grid.ny, s.grid.nz}, hi[3] = {0, 0, 0};
    bool changed = false;
    const std::vector<std::uint8_t> nothing(s.cells.empty() ? static_cast<std::size_t>(s.grid.nx) : 0, 0);
    const bool marks = grid.hasMoving();
    for (int k = 1; k <= s.grid.nz; ++k)
        for (int j = 1; j <= s.grid.ny; ++j) {
            // Without branches, so that the compiler can use SIMD: this loop visits the whole grid.
            std::uint8_t* const row  = next.data() + s.cellIndex(1, j, k);
            unsigned            bits = 0;
            for (int i = 1; i <= s.grid.nx; ++i) {
                const unsigned type   = static_cast<unsigned>(grid.at(i, j, k));
                const unsigned marked = marks && grid.isMoving(i, j, k) ? 1u : 0u;
                const unsigned moving = marked & unsigned(type == kSolid);
                const unsigned gap    = marked & unsigned(type == static_cast<unsigned>(CellType::Porous));  // see Gap.h
                const unsigned cell   = gap ? unsigned(kSolid | kGapBit) : type | (moving ? unsigned(kMovingBit) : 0u);
                row[i - 1] = static_cast<std::uint8_t>(cell);
                bits |= cell;
            }
            any   = any || bits != 0;
            moves = moves || (bits & kMovingBit) != 0;
            gaps  = gaps || (bits & kGapBit) != 0;
            const std::uint8_t* const was = s.cells.empty() ? nothing.data() : s.cells.data() + s.cellIndex(1, j, k);
            const bool same = std::equal(row, row + s.grid.nx, was);
            changed = changed || !same;
            if (same && (bits & kMovingBit) == 0) continue;
            for (int i = 1; i <= s.grid.nx; ++i) {
                if (row[i - 1] == was[i - 1] && (row[i - 1] & kMovingBit) == 0) continue;
                const int at[3] = {i, j, k};
                for (int a = 0; a < 3; ++a) {
                    lo[a] = std::min(lo[a], at[a]);
                    hi[a] = std::max(hi[a], at[a]);
                }
            }
        }
    if (!any) {
        clearObstacles();
        return true;
    }

    const GlStateGuard guard;
    // One cell more for the neighbours, whose velocity depends on the changed cells, and one for their ghost cells.
    // Outside this box the last step has left exactly what the passes below would write.
    CellBox box = CellBox::all(s.f->cells);
    if (s.byRegion && s.hasObstacles() && s.steps > 0) {
        const int size[3] = {box.nx, box.ny, box.nz};
        for (int a = 0; a < 3; ++a) {
            lo[a] = std::max(lo[a] - 2, 0);
            hi[a] = std::min(hi[a] + 2, size[a] - 1);
        }
        box = {lo[0], lo[1], lo[2], hi[0] - lo[0] + 1, hi[1] - lo[1] + 1, hi[2] - lo[2] + 1};
        if (!changed && !moves) box = {};  // only the numbers below may be new
    }
    if (changed || !s.byRegion) {
        s.multigridDirty = true;
        if (s.packed) s.packed->wallsDirty = true;
    }
    if (box.nx > 0) s.f->cells.uploadBytes(next, box);
    if (box.nx > 0 && s.hasObstacles() && (s.moves || moves)) s.fillUncovered(s.cells, next, s.bodyVelocity, box);
    s.cells = std::move(next);
    s.moves = moves;
    s.hasGaps = gaps;
    std::copy_n(grid.bodyVelocity, 3, s.bodyVelocity);
    s.porousDrag          = grid.porousDrag;
    s.porousDensityFilter = grid.porousDensityFilter;
    s.outflowRate         = grid.outflowRate;
    if (box.nx <= 0) return true;
    // Bring the current state in line with the new obstacles straight away.
    s.enforceSolidVelocity(1.0f, box);
    s.addSources(0.0f, false, box);  // no sources: only clears the solid cells
    s.drawingDirty = true;
    return true;
}

void GpuSolver::setObstaclesByRegion(bool on) { impl_->byRegion = on; }

void GpuSolver::setCornersByAxis(bool on) {
    Impl& s = *impl_;
    if (on && !s.cornerKernels) s.cornerKernels = std::make_unique<WallKernels>(s.path, true);
    s.cornersByAxis = on;
}

void GpuSolver::setFusedPasses(bool on) { impl_->fused = on; }

void GpuSolver::clearObstacles() {
    Impl& s = *impl_;
    if (!s.hasObstacles()) return;
    s.cells.clear();
    s.multigridDirty = true;
    s.moves = false;
    s.hasGaps = false;
    s.porousDrag = s.porousDensityFilter = s.outflowRate = 0.0f;
    s.f->cells.uploadBytes(std::vector<std::uint8_t>(static_cast<std::size_t>(s.f->cells.cells()), 0));
}

unsigned GpuSolver::densityTexture() const {
    impl_->updateDrawing();
    return impl_->f->drawing.id();
}

unsigned GpuSolver::colourTexture() const {
    if (!impl_->colour) return 0;
    impl_->updateDrawing();
    return impl_->colour->drawing.id();
}

DensityView GpuSolver::density() const {
    const Impl& s = *impl_;
    s.updateDrawing();
    s.f->drawing.download(s.hostDensity);
    DensityView view;
    view.nx      = s.grid.nx;
    view.ny      = s.grid.ny;
    view.nz      = s.grid.nz;
    view.strideJ = s.grid.nx;  // tightly packed, no ghost layer
    view.strideK = s.grid.nx * s.grid.ny;
    view.origin  = s.hostDensity.data();
    return view;
}

void GpuSolver::downloadVelocity(std::vector<float>& out) const { impl_->f->velocity.download(out); }
void GpuSolver::downloadPressure(std::vector<float>& out) const { impl_->f->pressure.download(out); }
void GpuSolver::downloadTemperature(std::vector<float>& out) const {
    std::vector<float> both;
    impl_->f->scalars.download(both);
    out.resize(both.size() / 2);
    for (std::size_t n = 0; n < out.size(); ++n) out[n] = both[2 * n + 1];
}
void GpuSolver::setProbes(const std::vector<std::array<int, 3>>& cells) { impl_->probes.set(cells); }
const std::vector<float>& GpuSolver::probeTemperatures() const { return impl_->probes.values(); }
const std::vector<float>& GpuSolver::ductFlows() const { return impl_->probes.flows(); }

// Same formulas as computeDiagnostics on the CPU (Solver/src/DiagnosticsCompute.cpp).
Diagnostics GpuSolver::diagnostics() const {
    const Impl& s = *impl_;
    std::vector<float> velocity, scalars, pressure, divergence;
    s.f->velocity.download(velocity);
    s.f->scalars.download(scalars);
    s.f->pressure.download(pressure);
    s.f->divergence.download(divergence);

    Diagnostics d;
    for (const std::vector<float>* field : {&velocity, &scalars, &pressure})
        for (float v : *field) d.nonFiniteCells += std::isfinite(v) ? 0 : 1;

    const std::size_t dj = static_cast<std::size_t>(s.grid.nx + 2);
    const std::size_t dk = dj * static_cast<std::size_t>(s.grid.ny + 2);
    double    maxSpeed2 = 0.0, sumDiv2 = 0.0;
    long long fluid = 0;
    for (int k = 1; k <= s.grid.nz; ++k)
        for (int j = 1; j <= s.grid.ny; ++j)
            for (int i = 1; i <= s.grid.nx; ++i) {
                const std::size_t c = s.cellIndex(i, j, k);
                if (s.hasObstacles() && isSolid(s.cells[c])) continue;
                const float* const u = velocity.data();
                const double divNow = 0.5 * (double(u[4 * (c + 1)]) - u[4 * (c - 1)] + u[4 * (c + dj) + 1] -
                                             u[4 * (c - dj) + 1] + u[4 * (c + dk) + 2] - u[4 * (c - dk) + 2]);
                const double lap = double(pressure[c - 1]) + pressure[c + 1] + pressure[c - dj] + pressure[c + dj] +
                                   pressure[c - dk] + pressure[c + dk] - 6.0 * pressure[c];
                d.maxDivBefore    = std::max(d.maxDivBefore, std::fabs(double(divergence[c])));
                d.maxDivAfter     = std::max(d.maxDivAfter, std::fabs(divNow));
                d.poissonResidual = std::max(d.poissonResidual, std::fabs(lap - divergence[c]));
                d.totalMass += scalars[2 * c];
                sumDiv2 += divNow * divNow;
                const double x = u[4 * c], y = u[4 * c + 1], z = u[4 * c + 2];
                maxSpeed2 = std::max(maxSpeed2, x * x + y * y + z * z);
                ++fluid;
            }
    d.computed    = true;
    d.rmsDivAfter = fluid ? std::sqrt(sumDiv2 / double(fluid)) : 0.0;
    d.maxSpeed    = std::sqrt(maxSpeed2);
    d.cfl         = d.maxSpeed * double(s.lastDt);
    return d;
}

} // namespace smoke::gpu
