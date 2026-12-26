// smoke_gpu_check (G0, GPU/README.md): can this computer run the GPU part?
//
//   1. opens an OpenGL context and prints vendor, GPU and version;
//   2. for EVERY path the context supports (compute: OpenGL 4.3+, fragment: 4.1+, decision D29):
//      a) runs a small kernel (check_neighbours.glsl) and compares every cell with the CPU result;
//      b) checks that filling a field reaches every cell of every layer;
//      c) runs a GpuSolver on a 64^3 grid: density zero at the start, smoke after a step, zero after reset;
//      d) solves the pressure with multigrid (D30) and checks that the error really falls;
//      e) checks that red-black SOR in packed storage gives the same smoke as on full textures (D36);
//      f) checks that red-black SOR does not lose smoke at walls, and that the colours follow the smoke (D32).
//
// Exit codes: 0 = OK, 1 = an error or a wrong result, 2 = no OpenGL 4.1+ context could be created.

#include "FieldTexture.h"
#include "GridKernel.h"
#include "smokegpu/GpuContext.h"
#include "smokegpu/GpuSolver.h"

#include <glad/glad.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace smoke::gpu;

// Different sizes per axis, not multiples of the work group size: swapped axes or a missed edge show up.
const smoke::GridSize kGrid{21, 14, 10};

bool checkKernel(GpuPath path) {
    GridKernel  kernel;
    std::string error;
    if (!kernel.load("check_neighbours.glsl", path, CellFormat::R, error)) {
        std::printf("  GRESKA: %s\n", error.c_str());
        return false;
    }

    FieldTexture x, y, out;
    x.allocate(kGrid);
    y.allocate(kGrid);
    out.allocate(kGrid);

    // Small integers: the formula is exact in float, so the GPU must give EXACTLY the CPU value.
    const float  a = 3.0f, untouched = -7.0f;
    const int    sx = x.sizeX(), sy = x.sizeY(), sz = x.sizeZ();
    const size_t dj = static_cast<size_t>(sx), dk = dj * static_cast<size_t>(sy);
    std::vector<float> hx(static_cast<size_t>(x.cells())), hy(hx.size()), expected(hx.size(), untouched);
    for (size_t q = 0; q < hx.size(); ++q) {
        hx[q] = static_cast<float>(q * 31 % 1021);
        hy[q] = static_cast<float>(q * 17 % 251);
    }
    for (int k = 1; k < sz - 1; ++k)
        for (int j = 1; j < sy - 1; ++j)
            for (int i = 1; i < sx - 1; ++i) {
                const size_t q = static_cast<size_t>(i) + dj * static_cast<size_t>(j) + dk * static_cast<size_t>(k);
                expected[q] = a * hx[q] + hy[q - 1] + 2 * hy[q + 1] + 4 * hy[q - dj] + 8 * hy[q + dj] +
                              16 * hy[q - dk] + 32 * hy[q + dk];
            }
    x.upload(hx);
    y.upload(hy);
    out.fill(untouched);  // the ghost layer must keep this value

    GLuint query = 0;
    glGenQueries(1, &query);
    kernel.use();
    kernel.setInput("x", 0, x);
    kernel.setInput("y", 1, y);
    kernel.set("a", a);
    glBeginQuery(GL_TIME_ELAPSED, query);
    kernel.run(out, CellBox::interior(out));
    glEndQuery(GL_TIME_ELAPSED);

    std::vector<float> result;
    out.download(result);
    GLuint64 ns = 0;
    glGetQueryObjectui64v(query, GL_QUERY_RESULT, &ns);
    glDeleteQueries(1, &query);

    size_t wrong = 0;
    for (size_t q = 0; q < result.size(); ++q)
        if (result[q] != expected[q]) ++wrong;
    // One run, no warm-up: this time only shows that GPU timing works; it is NOT a measurement (OPTIMIZATION.md).
    std::printf("  shader: %zu celija, %zu pogresnih, vrijeme GPU-a %.3f ms (jedno pokretanje, nije mjerenje)\n",
                result.size(), wrong, static_cast<double>(ns) / 1e6);
    return wrong == 0;
}

bool checkFill() {
    FieldTexture field;
    field.allocate(kGrid);
    std::vector<float> values;
    size_t wrong = 0;
    for (const float value : {5.0f, 0.0f}) {
        field.fill(value);
        field.download(values);
        for (float v : values)
            if (v != value) ++wrong;
    }
    std::printf("  brisanje polja: %zu pogresnih celija\n", wrong);
    return wrong == 0;
}

double totalDensity(const GpuSolver& solver) {
    const smoke::DensityView d = solver.density();
    double sum = 0.0;
    for (int k = 0; k < d.nz; ++k)
        for (int j = 0; j < d.ny; ++j)
            for (int i = 0; i < d.nx; ++i) sum += d.origin[i + d.strideJ * j + d.strideK * k];
    return sum;
}

bool checkSolver(GpuPath path) {
    GpuSolver    solver(smoke::GridSize{64, 64, 64}, smoke::SmokeParams{}, path);
    const double before = totalDensity(solver);
    solver.step();
    const double after = totalDensity(solver);
    solver.reset();
    const double cleared = totalDensity(solver);
    std::printf("  GpuSolver 64x64x64: ukupna gustina na pocetku %.4g, poslije koraka %.4g, poslije reseta %.4g\n",
                before, after, cleared);
    return before == 0.0 && after > 0.0 && cleared == 0.0;
}

// 8 V-cycles from p = 0. Measured on PC-1 for a box without obstacles: the error falls about 6 to 13 times per cycle
// until float precision stops it, about 1e-6 of the start. The limit leaves a wide margin.
bool checkMultigrid(GpuPath path) {
    constexpr double kLimit = 1e-4;
    smoke::SmokeParams params;
    GpuSolver solver(smoke::GridSize{40, 24, 33}, params, path);  // also an odd size
    for (int s = 0; s < 20; ++s) solver.step();
    PressureSettings multigrid;
    multigrid.method = PressureMethod::Multigrid;
    multigrid.cycles = 8;
    params.jacobiIterations = 0;
    const double start = solver.measurePressure(params, PressureSettings{}).rmsResidual;
    const double end   = solver.measurePressure(params, multigrid).rmsResidual;
    std::printf("  multigrid 40x24x33: ostatak %.3g -> %.3g poslije 8 V-ciklusa (granica %.0e pocetnog)\n", start, end,
                kLimit);
    return start > 0.0 && end < kLimit * start;
}

// A closed room with walls two cells thick around a source, inside a 48^3 box.
smoke::ObstacleGrid room(const smoke::GridSize& g) {
    smoke::ObstacleGrid o(g);
    for (int k = 1; k <= g.nz; ++k)
        for (int j = 1; j <= g.ny; ++j)
            for (int i = 1; i <= g.nx; ++i) {
                const int wall = std::min({i - 9, 40 - i, 28 - j, k - 9, 40 - k});  // the floor is the box
                if (wall == 0 || wall == 1) o.set(i, j, k, smoke::CellType::Solid);
            }
    return o;
}

// Nothing can leave the room, so the amount of smoke must not depend much on the pressure solver. SOR that also relaxes
// the solid cells loses a large part of it; well converged Jacobi is the measure.
bool checkWalls(GpuPath path) {
    constexpr double kLimit = 0.7;  // measured on PC-1: 0.84 without the solid cells, 0.32 with them
    const smoke::GridSize grid{48, 48, 48};
    const auto smokeAfter = [&](smoke::PressureSolver method, int iterations, bool skip) {
        smoke::SmokeParams p;
        p.pressureSolver    = method;
        p.jacobiIterations  = iterations;
        p.sorOmega          = 1.5f;
        p.warmStartPressure = true;
        p.dt                = 1.0f / 15.0f;
        p.buoyancyBeta      = 22.5f;  // a strong fire, as in the building scene: with weak smoke there is no loss
        p.source.temperatureRate = 40.0f;
        GpuSolver solver(grid, p, path);
        solver.pressure().sorSkipsSolids = skip;
        solver.setObstacles(room(grid));
        for (int s = 0; s < 100; ++s) solver.step();
        return totalDensity(solver);
    };
    const double jacobi = smokeAfter(smoke::PressureSolver::Jacobi, 80, true);
    const double sor    = smokeAfter(smoke::PressureSolver::RedBlackGaussSeidel, 6, true);
    const double asCpu  = smokeAfter(smoke::PressureSolver::RedBlackGaussSeidel, 6, false);
    std::printf("  dim u zatvorenoj sobi: Jacobi 80 = %.4g, SOR 6 = %.4g, SOR 6 po CPU pravilu = %.4g (granica %.1f od Jacobija)\n",
                jacobi, sor, asCpu, kLimit);
    return jacobi > 0.0 && sor > kLimit * jacobi;
}

// Red-black SOR in packed storage must do the same arithmetic as the older version: odd and even sizes, both rules for the
// solid cells, with and without obstacles, one of them moving (its cells change between the steps).
bool checkPackedSor(GpuPath path) {
    double worst = 0.0, most = 0.0;
    for (const smoke::GridSize grid : {smoke::GridSize{48, 48, 48}, smoke::GridSize{45, 31, 38}})
        for (const bool skip : {true, false})
            for (const bool obstacles : {true, false}) {
                std::vector<float> first;
                for (const bool isPacked : {true, false}) {
                    smoke::SmokeParams p;
                    p.pressureSolver    = smoke::PressureSolver::RedBlackGaussSeidel;
                    p.jacobiIterations  = 6;
                    p.sorOmega          = 1.5f;
                    p.warmStartPressure = true;
                    GpuSolver solver(grid, p, path);
                    solver.pressure().sorSkipsSolids = skip;
                    solver.pressure().packedSor   = isPacked;
                    for (int s = 0; s < 20; ++s) {
                        if (obstacles) {
                            smoke::ObstacleGrid o = room(grid);
                            for (int k = 14; k < 20; ++k)
                                for (int j = 12; j < 15; ++j)
                                    for (int i = 14; i < 19; ++i) {
                                        o.set(i + s / 4, j, k, smoke::CellType::Solid);
                                        o.setMoving(i + s / 4, j, k);
                                    }
                            solver.setObstacles(o);
                        }
                        solver.step();
                    }
                    const smoke::DensityView d = solver.density();
                    const std::size_t cells = static_cast<std::size_t>(grid.nx) * static_cast<std::size_t>(grid.ny) *
                                              static_cast<std::size_t>(grid.nz);
                    if (isPacked) first.assign(d.origin, d.origin + cells);
                    else
                        for (std::size_t c = 0; c < cells; ++c) {
                            worst = std::max(worst, std::fabs(double(first[c]) - d.origin[c]));
                            most  = std::max(most, double(d.origin[c]));
                        }
                }
            }
    std::printf("  SOR s pakovanim celijama: najveca razlika gustine %.3g (najveca gustina %.3g)\n", worst, most);
    return most > 0.0 && worst <= 1e-4 * most;
}

// setObstacles on the box around the change must leave the same bits as on the whole grid: after every call, after every
// step, with colours, for both ways of storing SOR and for multigrid. The obstacles: a block that slides (less than a cell
// per step), stops, jumps and goes to the corner of the box, a second one that appears and is taken away, a porous one.
enum class Compared { Region, Fused, FusedCorners };  // FusedCorners: with setCornersByAxis

bool checkObstacleRegion(GpuPath path, Compared what) {
    const smoke::GridSize grid{45, 31, 38};
    smoke::SmokeParams p;
    p.pressureSolver    = smoke::PressureSolver::RedBlackGaussSeidel;
    p.jacobiIterations  = 6;
    p.warmStartPressure = true;
    p.source.softEdge   = 0.5f;
    const auto block = [&](smoke::ObstacleGrid& o, int x, int y, int z, int size, smoke::CellType type, bool moving) {
        for (int k = z; k < std::min(z + size, grid.nz + 1); ++k)
            for (int j = y; j < std::min(y + size, grid.ny + 1); ++j)
                for (int i = x; i < std::min(x + size, grid.nx + 1); ++i) {
                    o.set(i, j, k, type);
                    if (moving) o.setMoving(i, j, k);
                }
    };
    const auto obstacles = [&](int s) {
        smoke::ObstacleGrid o = room(grid);
        const int x = s < 12 ? 16 + s / 3 : s < 16 ? 20 : s < 22 ? 28 : 1;
        block(o, x, s < 22 ? 5 : 1, s < 22 ? 16 : 1, 5, smoke::CellType::Solid, s < 12);
        if (s < 12) o.bodyVelocity[0] = 5.0f + 0.1f * static_cast<float>(s);
        if (s >= 6 && s < 18) block(o, 40, 27, 34, 6, smoke::CellType::Solid, false);  // in the far corner
        if (s >= 14) block(o, 20, 14, 18, 4, smoke::CellType::Porous, false);
        o.porousDrag = 3.0f;
        return o;
    };
    std::size_t wrong = 0, compared = 0;
    double      most = 0.0, worst = 0.0;
    for (const int method : {0, 1, 2}) {
        GpuSolver whole(grid, p, path), region(grid, p, path);
        if (what == Compared::Region) whole.setObstaclesByRegion(false);
        else                          whole.setFusedPasses(false);
        for (GpuSolver* solver : {&whole, &region}) {
            solver->setCornersByAxis(what == Compared::FusedCorners);
            solver->pressure().packedSor = method == 1;
            if (method == 2) solver->pressure().method = PressureMethod::Multigrid;
            solver->sourceColours().enabled = true;
        }
        const auto same = [&] {
            const smoke::Diagnostics a = whole.diagnostics(), b = region.diagnostics();
            wrong += a.totalMass != b.totalMass || a.maxSpeed != b.maxSpeed || a.maxDivAfter != b.maxDivAfter;
            const smoke::DensityView x = whole.density(), y = region.density();
            for (int c = 0; c < grid.nx * grid.ny * grid.nz; ++c, ++compared) {
                wrong += x.origin[c] != y.origin[c];
                most  = std::max(most, double(x.origin[c]));
                worst = std::max(worst, std::abs(double(x.origin[c]) - double(y.origin[c])));
            }
        };
        for (int s = 0; s < 30; ++s) {
            whole.setObstacles(obstacles(s));
            region.setObstacles(obstacles(s));
            same();
            whole.step();
            region.step();
            same();
        }
    }
    if (what != Compared::Region)
        std::printf("  spojeni prolazi sa zidovima%s: %zu od %zu vrijednosti drugacije, najvise %.3g (najveca gustina %.3g)\n",
                    what == Compared::FusedCorners ? ", uglovi po osi" : "", wrong, compared, worst, most);
    else
        std::printf("  setObstacles samo oko promjene: %zu od %zu vrijednosti drugacije nego na cijeloj mrezi\n", wrong, compared);
    // Another driver may round the fused formula differently.
    if (what != Compared::Region) return worst <= 1e-4 * most && most > 0.0;
    return wrong == 0 && most > 0.0;
}

// Two sources, red and blue, obstacles and fading. Every bit of smoke comes from a coloured source, so the amount in the
// colour texture must equal the density, and red + blue must equal the amount.
bool checkColours(GpuPath path) {
    const smoke::GridSize grid{48, 48, 48};
    smoke::SmokeParams p;
    p.source.x             = 0.35f;
    p.extraSourceCount     = 1;
    p.extraSources[0]      = p.source;
    p.extraSources[0].x    = 0.65f;
    p.fadeRate             = 0.05f;
    p.fadeFloor            = 0.001f;
    GpuSolver solver(grid, p, path);
    solver.setObstacles(room(grid));
    if (solver.colourTexture() != 0) return false;
    solver.sourceColours().enabled = true;
    solver.sourceColours().rgb[0]  = {1.0f, 0.0f, 0.0f};
    solver.sourceColours().rgb[1]  = {0.0f, 0.0f, 1.0f};
    for (int s = 0; s < 60; ++s) solver.step();

    const smoke::DensityView d = solver.density();
    std::vector<float> tint(static_cast<size_t>(grid.nx) * static_cast<size_t>(grid.ny) * static_cast<size_t>(grid.nz) * 4);
    glBindTexture(GL_TEXTURE_3D, solver.colourTexture());
    glGetTexImage(GL_TEXTURE_3D, 0, GL_RGBA, GL_FLOAT, tint.data());
    glBindTexture(GL_TEXTURE_3D, 0);
    double red = 0.0, blue = 0.0, worst = 0.0, most = 0.0;
    for (size_t c = 0; c < tint.size() / 4; ++c) {
        const float* t = &tint[4 * c];
        worst = std::max({worst, std::fabs(double(t[3]) - d.origin[c]), std::fabs(double(t[0]) + t[2] - t[3]),
                          std::fabs(double(t[1]))});
        most  = std::max(most, double(d.origin[c]));
        red += t[0];
        blue += t[2];
    }
    std::printf("  boje: crveni dim %.4g, plavi %.4g, najveca razlika od gustine %.3g (najveca gustina %.3g)\n", red, blue,
                worst, most);
    return red > 0.0 && blue > 0.0 && worst < 1e-3 * most;  // the drawing texture has 16-bit floats, 11 bits of precision
}

} // namespace

int main() {
    GpuContext  context;
    std::string error;
    if (!context.create(error)) {
        std::printf("GRESKA: %s\n", error.c_str());
        return 2;
    }
    const GlInfo& gl = context.info();
    std::printf("OpenGL %d.%d | %s | %s\n  %s\n", gl.major, gl.minor, gl.vendor.c_str(), gl.renderer.c_str(),
                gl.version.c_str());

    try {
        bool ok = true;
        for (const GpuPath path : {GpuPath::Compute, GpuPath::Fragment}) {
            if (!pathSupported(path)) {
                std::printf("put %s: nije dostupan na ovom racunaru\n", pathName(path));
                continue;
            }
            std::printf("put %s:\n", pathName(path));
            ok = checkKernel(path) && ok;
            ok = checkFill() && ok;
            ok = checkSolver(path) && ok;
            ok = checkMultigrid(path) && ok;
            ok = checkPackedSor(path) && ok;
            ok = checkObstacleRegion(path, Compared::Region) && ok;
            ok = checkObstacleRegion(path, Compared::Fused) && ok;
            ok = checkObstacleRegion(path, Compared::FusedCorners) && ok;
            ok = checkWalls(path) && ok;
            ok = checkColours(path) && ok;
            const GLenum glError = glGetError();
            if (glError != GL_NO_ERROR) {
                std::printf("  GRESKA: OpenGL greska 0x%x\n", glError);
                ok = false;
            }
        }
        if (ok) std::printf("OK: GPU dio radi na ovom racunaru, koristi se put %s.\n", pathName(bestPath()));
        else    std::printf("NIJE PROSLO.\n");
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::printf("GRESKA: %s\n", e.what());
        return 1;
    }
}
