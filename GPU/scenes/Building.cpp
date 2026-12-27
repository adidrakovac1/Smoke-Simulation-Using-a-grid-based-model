#include "Building.h"

#include <algorithm>
#include <cmath>

namespace smoke::scenes {

namespace {

constexpr float kX = 10.8f, kZ = 8.4f;     // inside: x in [-kX, kX], z in [-kZ, kZ]
constexpr float kWall = 0.2f, kClear = 3.0f;  // wall thickness, clear height of a storey
// Doorways reach the ceiling, as in the house (D23): behind a lintel the hot smoke stays in the room.
constexpr float kDoorTop = kClear, kSill = 0.9f, kWindowTop = 2.7f;
constexpr float kHall = 1.2f;              // the corridor: |z| < kHall
constexpr float kSplit = 3.5f;             // inner face of the walls between the rooms: |x| = kSplit
constexpr float kStairX = 1.2f, kStairZ0 = 2.4f, kStairZ1 = 7.2f;  // the opening in the slab
constexpr float kDoorWidth = 1.4f, kDoorTravel = 1.5f, kDoorSpeed = 0.5f;  // fire door: metres, m/s
// The smoke fades in the open air, from 0.6 m outside the inner face of the wall (the same idea as D23).
constexpr float kClearAir = 0.6f, kOutflowRate = 3.0f;

using Gap = std::array<float, 2>;

// Wall along x between z0 and z1, with openings from y0 + sill to y0 + top.
void wallX(std::vector<Block>& b, Part part, float xa, float xb, float z0, float z1, float y0, float sill, float top,
           std::initializer_list<Gap> gaps, bool alongZ = false) {
    const auto add = [&](float a, float c, float lo, float hi) {
        if (c - a < 1e-4f || hi - lo < 1e-4f) return;
        if (alongZ) b.push_back({part, {z0, lo, a}, {z1, hi, c}});
        else b.push_back({part, {a, lo, z0}, {c, hi, z1}});
    };
    float from = xa;
    for (const Gap& g : gaps) {
        add(from, g[0], y0, y0 + kClear);
        add(g[0], g[1], y0, y0 + sill);
        add(g[0], g[1], y0 + top, y0 + kClear);
        from = g[1];
    }
    add(from, xb, y0, y0 + kClear);
}

void wallZ(std::vector<Block>& b, Part part, float za, float zb, float x0, float x1, float y0, float sill, float top,
           std::initializer_list<Gap> gaps) {
    wallX(b, part, za, zb, x0, x1, y0, sill, top, gaps, true);
}

void table(std::vector<Block>& b, float x, float y, float z, float w, float d) {
    b.push_back({Part::Wood, {x, y + 0.7f, z}, {x + w, y + 0.8f, z + d}});
    for (const float lx : {x, x + w - 0.1f})
        for (const float lz : {z, z + d - 0.1f}) b.push_back({Part::Wood, {lx, y, lz}, {lx + 0.1f, y + 0.7f, lz + 0.1f}});
}

void sofa(std::vector<Block>& b, float x, float y, float z, float w) {
    b.push_back({Part::Fabric, {x, y, z}, {x + w, y + 0.4f, z + 0.9f}});
    b.push_back({Part::Fabric, {x, y + 0.4f, z}, {x + w, y + 0.9f, z + 0.3f}});
}

void bed(std::vector<Block>& b, float x, float y, float z) {
    b.push_back({Part::Wood, {x, y, z}, {x + 1.6f, y + 0.3f, z + 2.0f}});
    b.push_back({Part::Fabric, {x, y + 0.3f, z}, {x + 1.6f, y + 0.5f, z + 2.0f}});
}

void box(std::vector<Block>& b, Part part, float x, float y, float z, float w, float h, float d) {
    b.push_back({part, {x, y, z}, {x + w, y + h, z + d}});
}

std::vector<Block> makeBlocks() {
    std::vector<Block> b;
    const float ox = kX + kWall, oz = kZ + kWall;
    b.push_back({Part::Floor, {-ox, -0.15f, -oz}, {ox, 0.0f, oz}});
    b.push_back({Part::Roof, {-ox, 2 * kStorey - kWall, -oz}, {ox, 2 * kStorey, oz}});
    // The slab around the opening of the stairs; it goes through the outer wall.
    b.push_back({Part::Slab, {-ox, kClear, -oz}, {ox, kStorey, kStairZ0}});
    b.push_back({Part::Slab, {-ox, kClear, kStairZ1}, {ox, kStorey, oz}});
    b.push_back({Part::Slab, {-ox, kClear, kStairZ0}, {-kStairX, kStorey, kStairZ1}});
    b.push_back({Part::Slab, {kStairX, kClear, kStairZ0}, {ox, kStorey, kStairZ1}});

    for (int storey = 0; storey < 2; ++storey) {
        const float y = kStorey * static_cast<float>(storey);
        const Gap west{-8.4f, -6.0f}, middle{-1.2f, 1.2f}, east{6.0f, 8.4f}, hallEnd{-0.8f, 0.8f};
        wallX(b, Part::OuterWall, -ox, ox, -oz, -kZ, y, kSill, kWindowTop, {west, middle, east});
        wallX(b, Part::OuterWall, -ox, ox, kZ, oz, y, kSill, kWindowTop, {west, middle, east});
        if (storey == 0) wallZ(b, Part::OuterWall, -kZ, kZ, -ox, -kX, y, 0.0f, kDoorTop, {hallEnd});  // main door
        else wallZ(b, Part::OuterWall, -kZ, kZ, -ox, -kX, y, kSill, kWindowTop, {hallEnd});
        wallZ(b, Part::OuterWall, -kZ, kZ, kX, ox, y, kSill, kWindowTop, {hallEnd});

        const Gap doorWest{-7.8f, -6.6f}, doorMiddle{-0.6f, 0.6f}, doorEast{6.6f, 7.8f}, stairs{-1.6f, 1.6f};
        wallX(b, Part::InnerWall, -kX, kX, -kHall - kWall, -kHall, y, 0.0f, kDoorTop, {doorWest, doorMiddle, doorEast});
        wallX(b, Part::InnerWall, -kX, kX, kHall, kHall + kWall, y, 0.0f, kDoorTop, {doorWest, stairs, doorEast});
        for (const float x : {-kSplit - kWall, kSplit}) {
            wallZ(b, Part::InnerWall, -kZ, -kHall - kWall, x, x + kWall, y, 0.0f, kDoorTop, {});
            wallZ(b, Part::InnerWall, kHall + kWall, kZ, x, x + kWall, y, 0.0f, kDoorTop, {});
        }
    }

    // 16 steps of 0.2 m; the space below them is open, as under a real staircase.
    for (int n = 0; n < 16; ++n) {
        const float top = 0.2f * static_cast<float>(n + 1), z = kStairZ0 + 0.3f * static_cast<float>(n);
        b.push_back({Part::Stairs, {-1.0f, std::max(0.0f, top - 0.4f), z}, {1.0f, top, z + 0.3f}});
    }
    const float rail = kStorey + 0.9f;
    for (const float x : {-kStairX - 0.05f, kStairX}) {
        b.push_back({Part::Rail, {x, rail, kStairZ0}, {x + 0.05f, rail + 0.05f, kStairZ1}});
        for (int n = 0; n <= 8; ++n) {
            const float z = kStairZ0 + 0.59f * static_cast<float>(n);
            b.push_back({Part::Rail, {x, kStorey, z}, {x + 0.05f, rail, z + 0.05f}});
        }
    }
    b.push_back({Part::Rail, {-kStairX, rail, kStairZ0 - 0.05f}, {kStairX, rail + 0.05f, kStairZ0}});

    // Furniture stands right at the walls: a gap one cell wide behind it is too narrow for the grid.
    const float u = kStorey;  // upper floor
    // Ground floor: the burning kitchen, living room, store; laundry, workshop.
    box(b, Part::Appliance, -10.8f, 0.0f, -8.0f, 0.6f, 0.9f, 4.4f);
    box(b, Part::Appliance, -10.8f, 0.0f, -3.4f, 0.7f, 1.9f, 0.7f);
    table(b, -6.2f, 0.0f, -6.4f, 1.0f, 2.0f);
    sofa(b, -1.3f, 0.0f, -8.0f, 2.6f);
    table(b, -0.6f, 0.0f, -6.2f, 1.2f, 0.8f);
    box(b, Part::Wood, -3.5f, 0.0f, -4.6f, 0.4f, 1.8f, 1.8f);
    for (const float x : {4.4f, 9.6f}) box(b, Part::Wood, x, 0.0f, -7.6f, 0.5f, 2.0f, 4.0f);
    box(b, Part::Appliance, -10.8f, 0.0f, 7.6f, 2.0f, 0.9f, 0.8f);
    box(b, Part::Wood, -4.3f, 0.0f, 3.0f, 0.6f, 2.0f, 2.4f);
    table(b, 5.6f, 0.0f, 4.4f, 2.8f, 1.2f);
    box(b, Part::Wood, 10.3f, 0.0f, 3.0f, 0.5f, 2.0f, 3.0f);
    // Upper floor: bedrooms on the south side, a bedroom and an office on the north side.
    bed(b, -8.0f, u, -6.2f);
    box(b, Part::Wood, -10.8f, u, -4.0f, 0.6f, 2.0f, 2.0f);
    bed(b, -0.8f, u, -6.4f);
    box(b, Part::Wood, 2.9f, u, -4.6f, 0.6f, 2.0f, 2.0f);
    bed(b, 6.4f, u, -6.2f);
    box(b, Part::Wood, 10.2f, u, -4.0f, 0.6f, 2.0f, 2.0f);
    bed(b, -8.0f, u, 4.2f);
    box(b, Part::Wood, -10.8f, u, 2.4f, 0.6f, 2.0f, 2.0f);
    table(b, 5.4f, u, 5.0f, 1.8f, 0.9f);
    table(b, 8.0f, u, 5.0f, 1.8f, 0.9f);
    box(b, Part::Wood, 3.7f, u, 2.6f, 0.4f, 2.0f, 3.0f);
    return b;
}

std::vector<Window> makeWindows() {
    std::vector<Window> w;
    for (int storey = 0; storey < 2; ++storey) {
        const float y0 = kStorey * static_cast<float>(storey) + kSill, y1 = kStorey * static_cast<float>(storey) + kWindowTop;
        for (const float x : {-8.4f, -1.2f, 6.0f}) {
            w.push_back({{x, y0, -kZ - kWall}, {x + 2.4f, y1, -kZ}, storey});
            w.push_back({{x, y0, kZ}, {x + 2.4f, y1, kZ + kWall}, storey});
        }
        if (storey == 1) w.push_back({{-kX - kWall, y0, -0.8f}, {-kX, y1, 0.8f}, storey});
        w.push_back({{kX, y0, -0.8f}, {kX + kWall, y1, 0.8f}, storey});
    }
    return w;
}

float cellSize(const GridSize& g) { return kBuildingBoxSize.x / static_cast<float>(g.nx); }

// The cells whose centre is inside the block.
void fill(ObstacleGrid& grid, const Vec3& lo, const Vec3& hi, bool moving = false, CellType type = CellType::Solid) {
    const GridSize g = grid.size();
    const float    h = cellSize(g);
    const auto range = [h](float a, float b, float origin, int n, int& first, int& last) {
        first = std::max(1, static_cast<int>(std::ceil((a - origin) / h + 0.499f)));
        last  = std::min(n, static_cast<int>(std::floor((b - origin) / h + 0.501f)));
    };
    int i0, i1, j0, j1, k0, k1;
    range(lo.x, hi.x, kBuildingBoxMin.x, g.nx, i0, i1);
    range(lo.y, hi.y, kBuildingBoxMin.y, g.ny, j0, j1);
    range(lo.z, hi.z, kBuildingBoxMin.z, g.nz, k0, k1);
    for (int k = k0; k <= k1; ++k)
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i) {
                grid.set(i, j, k, type);
                if (moving) grid.setMoving(i, j, k);  // for Porous: a gap
            }
}

// The ducts go through walls that are already there: first the air inside, then the sheet metal around it.
void addDucts(const Ventilation& ventilation, ObstacleGrid& grid) {
    for (std::size_t n = 0; n < buildingDucts().size(); ++n) {
        fill(grid, buildingDucts()[n].lo, buildingDucts()[n].hi, false, CellType::Fluid);
        for (const Block& b : buildingDuctBlocks(ventilation, n)) fill(grid, b.lo, b.hi);
    }
}

// The kitchen fire, a smouldering heap in the store, a burning desk in the office upstairs. The rates are chosen by
// eye, like those of the house (D22).
constexpr std::array<SourcePlace, 3> kSources{SourcePlace{{-9.0f, 0.5f, -5.4f}, 0.50f, 25.0f, 40.0f},
                                              SourcePlace{{7.2f, 0.4f, -5.6f}, 0.35f, 18.0f, 16.0f},
                                              SourcePlace{{6.3f, kStorey + 1.1f, 5.4f}, 0.30f, 20.0f, 24.0f}};

} // namespace

const std::vector<Block>& buildingBlocks() {
    static const std::vector<Block> blocks = makeBlocks();
    return blocks;
}

// Every coordinate is a multiple of 0.2 m, so the ducts fall on whole cells of both grids (0.1 m and 1/15 m). The openings of
// the two ducts in one room are apart, or the air would go from one straight into the other.
const std::array<Duct, 2>& buildingDucts() {
    static const std::array<Duct, 2> ducts{
        Duct{"Odvod dima", {-8.0f, 2.4f, -5.6f}, {kX + kWall, kClear, -5.0f}, 8.4f, 1,
             {Grille{"Kuhinja", -8.2f, -8.0f, true}, Grille{"Dnevna", 1.0f, 2.2f}, Grille{"Ostava", 7.0f, 8.2f}}},
        Duct{"Svjez zrak", {-5.4f, 2.4f, -7.6f}, {kX + kWall, kClear, -7.0f}, 6.6f, -1,
             {Grille{"Kuhinja", -5.2f, -4.0f}, Grille{"Dnevna", -2.2f, -1.0f}, Grille{"Ostava", 5.2f, 6.4f}}}};
    return ducts;
}

std::vector<Block> buildingDuctBlocks(const Ventilation& ventilation, std::size_t duct) {
    std::vector<Block> b;
    const Duct& d = buildingDucts()[duct];
    const Vec3  lo{d.lo.x - kDuctWall, d.lo.y - kDuctWall, d.lo.z - kDuctWall}, hi{d.hi.x, d.hi.y, d.hi.z + kDuctWall};
    b.push_back({Part::Duct, lo, {hi.x, hi.y, d.lo.z}});  // sides
    b.push_back({Part::Duct, {lo.x, lo.y, d.hi.z}, hi});
    // The end in the kitchen, unless its grille is there; the other end is open.
    if (!d.grilles[0].atEnd || !ventilation.open[duct][0]) b.push_back({Part::Duct, {lo.x, d.lo.y, d.lo.z}, {d.lo.x, d.hi.y, d.hi.z}});
    if (!ventilation.outside) b.push_back({Part::Duct, {d.flap, d.lo.y, d.lo.z}, {d.flap + kDuctWall, d.hi.y, d.hi.z}});
    if (ventilation.dampersClosed()) b.push_back({Part::Duct, {kDamperFrom, d.lo.y, d.lo.z}, {kDamperTo, d.hi.y, d.hi.z}});
    float from = lo.x;  // the bottom, between the open grilles
    for (std::size_t g = 0; g < d.grilles.size(); ++g) {
        if (!ventilation.open[duct][g] || d.grilles[g].atEnd) continue;
        b.push_back({Part::Duct, {from, lo.y, d.lo.z}, {d.grilles[g].from, d.lo.y, d.hi.z}});
        from = d.grilles[g].to;
    }
    b.push_back({Part::Duct, {from, lo.y, d.lo.z}, {d.hi.x, d.lo.y, d.hi.z}});
    return b;
}

std::vector<std::array<int, 3>> buildingFuses(const Ventilation& ventilation, const GridSize& grid) {
    std::vector<std::array<int, 3>> cells;
    if (!ventilation.on) return cells;
    const float h = cellSize(grid);
    const auto  cell = [&](float metres, float origin) { return static_cast<int>(std::floor((metres - origin) / h)) + 1; };
    for (const Duct& d : buildingDucts())
        cells.push_back({cell(kDamperFrom - 0.1f, kBuildingBoxMin.x), cell(d.hi.y - 0.5f * h, kBuildingBoxMin.y), cell(0.5f * (d.lo.z + d.hi.z), kBuildingBoxMin.z)});
    return cells;
}

float buildingCelsius(float temperature, const SmokeParams& params, const GridSize& grid) {
    const float acceleration = params.buoyancyBeta * (temperature - params.ambientTemp) * cellSize(grid);  // m/s^2
    return kRoomCelsius + acceleration / 9.81f * (273.15f + kRoomCelsius);
}

bool updateBuildingDampers(Ventilation& v, const std::vector<float>& fuseCelsius) {
    if (!v.on || v.damper != Damper::Automatic || v.outside || v.tripped) return false;
    v.tripped = std::any_of(fuseCelsius.begin(), fuseCelsius.end(), [](float t) { return t >= kFuseCelsius; });
    return v.tripped;
}

std::vector<gpu::DuctAir> buildingDuctAir(const Ventilation& ventilation, const GridSize& grid) {
    std::vector<gpu::DuctAir> air;
    if (!ventilation.on) return air;
    const float h = cellSize(grid);
    const auto  cells = [&](float metres, float origin) { return static_cast<int>(std::lround((metres - origin) / h)); };  // cells before it
    for (std::size_t n = 0; n < buildingDucts().size(); ++n) {
        const Duct&  d = buildingDucts()[n];
        gpu::DuctAir a;
        a.first     = {cells(d.lo.x, kBuildingBoxMin.x) + 1, cells(d.lo.y, kBuildingBoxMin.y) + 1, cells(d.lo.z, kBuildingBoxMin.z) + 1};
        a.last      = {cells(d.hi.x, kBuildingBoxMin.x), cells(d.hi.y, kBuildingBoxMin.y), cells(d.hi.z, kBuildingBoxMin.z)};
        const float height = d.hi.y - d.lo.y, width = d.hi.z - d.lo.z;
        a.cellSize  = h;
        a.diameter  = 2.0f * height * width / (height + width);
        a.roughness = kDuctRoughness;
        if (ventilation.fan && !ventilation.dampersClosed() && (n == 0 || ventilation.outside)) {
            const float from = n == 0 ? kDuctFanFrom : kFreshFanFrom, to = n == 0 ? kDuctFanTo : kFreshFanTo;
            a.fanFirst     = cells(from, kBuildingBoxMin.x) + 1;
            a.fanLast      = cells(to, kBuildingBoxMin.x);
            a.flowAt       = cells(d.flow > 0 ? from - 1.0f : to + 1.0f, kBuildingBoxMin.x);  // 1 m before the fan
            a.fanDirection = static_cast<float>(d.flow);
            a.fanPressure  = kDuctFanPressure;
            a.fanFlow      = kDuctFanFlow;
        }
        air.push_back(a);
    }
    return air;
}

const std::vector<Window>& buildingWindows() {
    static const std::vector<Window> windows = makeWindows();
    return windows;
}

const std::array<FanPlace, 2>& buildingFans() {
    // In the corridor from the burning room towards the stairs, and upstairs towards the window at the east end.
    static const std::array<FanPlace, 2> fans{FanPlace{{-5.0f, 1.1f, 0.4f}, 0.3f, 6.0f, 3.0f},
                                              FanPlace{{4.0f, kStorey + 1.1f, 0.0f}, 0.3f, 7.0f, 3.0f}};
    return fans;
}

const std::array<SourcePlace, 3>& buildingSources() { return kSources; }

const std::vector<Opening>& buildingDoorways() {
    static const std::vector<Opening> doorways = [] {
        std::vector<Opening> d;
        for (int storey = 0; storey < 2; ++storey) {
            const float y = kStorey * static_cast<float>(storey) + 1.1f, z = kHall + 0.5f * kWall;
            for (const float x : {-7.2f, 0.0f, 7.2f})
                for (const float side : {-z, z}) d.push_back({{x, y, side}, storey});
        }
        d.push_back({{-kX - 0.5f * kWall, 1.1f, 0.0f}, 0});  // the main door
        return d;
    }();
    return doorways;
}

void buildingInside(int storey, Vec3& from, Vec3& to) {
    const float y = kStorey * static_cast<float>(storey);
    from = {-kX, y, -kZ};
    to   = {kX, y + kClear, kZ};
}

bool isFurniture(Part part) { return part == Part::Wood || part == Part::Fabric || part == Part::Appliance; }

Block buildingDoor(const BuildingState& state) {
    const float x = -7.9f + kDoorTravel * state.door;
    return {Part::Appliance, {x, 0.0f, -kHall}, {x + kDoorWidth, kDoorTop, -kHall + kWall}};
}

GridSize buildingGrid(float cell) {
    const auto cells = [cell](float metres) { return static_cast<int>(std::lround(metres / cell)); };
    return {cells(kBuildingBoxSize.x), cells(kBuildingBoxSize.y), cells(kBuildingBoxSize.z)};
}

int buildingCycles(const GridSize& grid) { return cellSize(grid) > 0.099f ? 1 : 2; }

void buildingParams(const BuildingState& state, const GridSize& grid, SmokeParams& p) {
    const float h = cellSize(grid);
    p.pressureSolver    = PressureSolver::RedBlackGaussSeidel;
    p.sorOmega          = 1.5f;
    p.jacobiIterations  = 6;
    p.warmStartPressure = true;
    p.dt                = 1.0f / 15.0f;
    p.buoyancyBeta      = 30.0f * 0.075f / h;  // the house's 30 on 0.075 m cells: the same acceleration in m/s^2
    p.extraSourceCount  = 2;
    for (int n = 0; n < 3; ++n) {
        const SourcePlace& from = kSources[static_cast<std::size_t>(n)];
        SmokeSource&       to   = n == 0 ? p.source : p.extraSources[static_cast<std::size_t>(n - 1)];
        to.x = (from.centre.x - kBuildingBoxMin.x) / kBuildingBoxSize.x;
        to.y = (from.centre.y - kBuildingBoxMin.y) / kBuildingBoxSize.y;
        to.z = (from.centre.z - kBuildingBoxMin.z) / kBuildingBoxSize.z;
        to.radius          = state.sources[static_cast<std::size_t>(n)] ? from.radius / kBuildingBoxSize.x : 0.0f;
        to.densityRate     = from.density;
        to.temperatureRate = from.temperature;
        to.softEdge        = kSourceSoftEdge;
    }
    p.fanCount = 2;
    for (std::size_t n = 0; n < 2; ++n) {
        const FanPlace& from = buildingFans()[n];
        SmokeFan        fan;
        fan.x = (from.face.x - kBuildingBoxMin.x) / kBuildingBoxSize.x;
        fan.y = (from.face.y - kBuildingBoxMin.y) / kBuildingBoxSize.y;
        fan.z = (from.face.z - kBuildingBoxMin.z) / kBuildingBoxSize.z;
        fan.radius          = from.radius / kBuildingBoxSize.x;
        fan.reach           = from.reach / kBuildingBoxSize.x;
        fan.spread          = 0.15f;
        fan.speed           = state.fans[n] ? from.speed / h : 0.0f;
        fan.response        = 4.0f;
        fan.blockedBySolids = true;
        p.fans[n]           = fan;
    }
}

void buildingObstacles(const BuildingState& state, const GridSize& grid, ObstacleGrid& out, bool furniture) {
    out = ObstacleGrid(grid);
    const float h = cellSize(grid);
    for (int k = 1; k <= grid.nz; ++k)
        for (int i = 1; i <= grid.nx; ++i) {
            const float x = kBuildingBoxMin.x + (static_cast<float>(i) - 0.5f) * h;
            const float z = kBuildingBoxMin.z + (static_cast<float>(k) - 0.5f) * h;
            if (std::max(std::fabs(x) - kX, std::fabs(z) - kZ) < kClearAir) continue;
            for (int j = 1; j <= grid.ny; ++j) out.set(i, j, k, CellType::Outflow);
        }
    out.outflowRate = kOutflowRate;
    for (const Block& b : buildingBlocks())
        if (b.part != Part::Rail && b.part != Part::Floor && (furniture || !isFurniture(b.part))) fill(out, b.lo, b.hi);
    for (const Window& w : buildingWindows())
        if (!state.windowsOpen[static_cast<std::size_t>(w.storey)]) fill(out, w.lo, w.hi);
    if (state.ventilation.on) addDucts(state.ventilation, out);
}

void addBuildingDoor(const BuildingState& state, float doorVelocity, ObstacleGrid& grid) {
    const Block door = buildingDoor(state);
    fill(grid, door.lo, door.hi, doorVelocity != 0.0f);
    grid.bodyVelocity[0] = doorVelocity / cellSize(grid.size());  // cells/s
}

float moveBuildingDoor(BuildingState& state, float dt) {
    const float before = state.door, limit = kDoorSpeed * dt / kDoorTravel;
    state.door += std::clamp(state.doorGoal - state.door, -limit, limit);
    return dt > 0.0f ? (state.door - before) * kDoorTravel / dt : 0.0f;
}

const float kDoorMiddle = 0.5f * kDoorTop;

const std::vector<Door>& buildingDoors() {
    static const std::vector<Door> doors = [] {
        std::vector<Door> d;
        // An opening from a to b in a wall of the corridor; the leaf is on the corridor side and 0.1 m wider on both sides.
        const auto add = [&](const char* name, int storey, bool north, float a, float b, bool fireDoor) {
            const float y = kStorey * static_cast<float>(storey), z = north ? kHall - kWall : -kHall;
            d.push_back({name, storey, {Part::Wood, {a - 0.1f, y, z}, {b + 0.1f, y + kDoorTop, z + kWall}}, 0, b - a + 0.3f, fireDoor});
        };
        add("Kuhinja (protivpozarna)", 0, false, -7.8f, -6.6f, true);
        add("Dnevna", 0, false, -0.6f, 0.6f, false);
        add("Ostava", 0, false, 6.6f, 7.8f, false);
        add("Veseraj", 0, true, -7.8f, -6.6f, false);
        add("Radionica", 0, true, 6.6f, 7.8f, false);
        add("Stepeniste", 0, true, -1.6f, 1.6f, true);
        d.push_back({"Glavni ulaz", 0, {Part::Wood, {-kX - 2.0f * kWall, 0.0f, -0.9f}, {-kX - kWall, kDoorTop, 0.9f}}, 2, 1.9f, false});
        add("Spavaca 1", 1, false, -7.8f, -6.6f, false);
        add("Spavaca 2", 1, false, -0.6f, 0.6f, false);
        add("Spavaca 3", 1, false, 6.6f, 7.8f, false);
        add("Spavaca 4", 1, true, -7.8f, -6.6f, false);
        add("Ured", 1, true, 6.6f, 7.8f, false);
        add("Stepeniste", 1, true, -1.6f, 1.6f, true);
        return d;
    }();
    return doors;
}

Block buildingDoorLeaf(const Door& door, float open) {
    Block leaf = door.closed;
    const float by = door.travel * open;
    (door.axis == 0 ? leaf.lo.x : leaf.lo.z) += by;
    (door.axis == 0 ? leaf.hi.x : leaf.hi.z) += by;
    return leaf;
}

Vec3 moveBuildingDoors(std::vector<DoorState>& states, float dt) {
    const std::vector<Door>& doors = buildingDoors();
    int   axis = -1;
    bool  opening = false;
    float fastest = 0.0f;
    for (std::size_t n = 0; n < states.size(); ++n) {
        DoorState& s = states[n];
        s.moving = false;
        if (s.open == s.goal || dt <= 0.0f) continue;
        if (axis < 0) {  // the first one that has to move decides for this step
            axis    = doors[n].axis;
            opening = s.goal > s.open;
        }
        if (doors[n].axis != axis || (s.goal > s.open) != opening) continue;
        const float limit = kDoorSpeed * dt / doors[n].travel, by = std::clamp(s.goal - s.open, -limit, limit);
        s.open  += by;
        s.moving = true;
        fastest  = std::max(fastest, std::fabs(by) * doors[n].travel / dt);
    }
    const float v = opening ? fastest : -fastest;
    return {axis == 0 ? v : 0.0f, 0.0f, axis == 2 ? v : 0.0f};
}

void addBuildingDoors(const std::vector<DoorState>& states, bool leaking, const Vec3& velocity, ObstacleGrid& grid) {
    const float h = cellSize(grid.size());
    for (std::size_t n = 0; n < states.size(); ++n) {
        const Door& door = buildingDoors()[n];
        const Block leaf = buildingDoorLeaf(door, states[n].open);
        fill(grid, leaf.lo, leaf.hi, states[n].moving);
        if (!leaking || states[n].open != 0.0f) continue;
        // One row of gap cells along the top and the sides of the opening; at the sides the leaf is 0.1 m wider than that.
        const bool alongX = door.axis == 0;
        Vec3 lo = leaf.lo, hi = leaf.hi;
        (alongX ? lo.x : lo.z) += 0.1f;
        (alongX ? hi.x : hi.z) -= 0.1f;
        const auto gap = [&](const Vec3& from, const Vec3& to) { fill(grid, from, to, true, CellType::Porous); };
        gap({lo.x, hi.y - h, lo.z}, hi);
        gap(lo, alongX ? Vec3{lo.x + h, hi.y, hi.z} : Vec3{hi.x, hi.y, lo.z + h});
        gap(alongX ? Vec3{hi.x - h, lo.y, lo.z} : Vec3{lo.x, lo.y, hi.z - h}, hi);
    }
    grid.bodyVelocity[0] = velocity.x / h;  // cells/s
    grid.bodyVelocity[1] = velocity.y / h;
    grid.bodyVelocity[2] = velocity.z / h;
}

} // namespace smoke::scenes
