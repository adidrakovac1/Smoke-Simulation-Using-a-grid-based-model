// smoke_gpu_duct (D43, GPU/README.md, section 13): do the ventilation ducts of the building carry air as they should?
//
//   smoke_gpu_duct [--celija 0.1] [--koraci 900] [--sve da|ne] [--profil da|ne]
//
// Every door and window is closed and nothing burns; a SmokeFan inside the supply duct moves the air. Air is incompressible,
// so what goes through one section of a duct must go through every other one, and come back through the return duct:
//   1. flow: the same in all sections between two grilles, and supply = return, as the mean of the second half of the steps.
//      --sve da repeats it for several pressure solvers: a narrow, long duct asks more of them than a room;
//   2. one duct alone (the return is closed): a sealed room cannot take in air, so almost no flow;
//   3. geometry: the cells of the ducts, no hole in the sheet metal except the open grilles;
//   4. smoke: with the ducts it reaches the closed store, without them it does not, and none leaks into the living room
//      that the ducts pass through.
//
// Exit codes: 0 = OK, 1 = a wrong result, 2 = no OpenGL context.

#include "Building.h"
#include "smokegpu/GpuContext.h"
#include "smokegpu/GpuSolver.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace smoke::scenes;
using smoke::CellType;
using smoke::gpu::GpuSolver;
using smoke::gpu::PressureMethod;

constexpr float kDt = 1.0f / 30.0f;  // the step of the building window (D39)

struct Options {
    float cell    = 0.1f;
    int   steps   = 900;
    bool  all     = false;  // every pressure solver, not only the one of the building window
    bool  profile = false;
};

int cellAt(float metres, float origin, float h) { return static_cast<int>(std::lround((metres - origin) / h)) + 1; }  // the first cell after it

// Ground floor and upper floor sealed: every door and window closed, no gaps.
smoke::ObstacleGrid sealedBuilding(const smoke::GridSize& grid, const Ventilation& ventilation) {
    BuildingState state;
    state.windowsOpen = {false, false};
    state.ventilation = ventilation;
    smoke::ObstacleGrid o;
    buildingObstacles(state, grid, o, false);
    addBuildingDoors(std::vector<DoorState>(buildingDoors().size(), DoorState{0.0f, 0.0f, false}), false, {}, o);
    return o;
}

// The parameters of the building window; the fan stands in the supply duct, in the living room, and fills it.
smoke::SmokeParams parameters(const smoke::GridSize& grid, bool fire, bool fan) {
    BuildingState state;
    state.sources = {fire, false, false};
    smoke::SmokeParams p;
    buildingParams(state, grid, p);
    p.dt = kDt;
    p.source.temperatureRate = 10.0f;  // as in the window (D37)
    p.fanCount = fan ? 1 : 0;
    const Duct& d = buildingDucts()[0];
    smoke::SmokeFan f;
    f.x      = (-3.0f - kBuildingBoxMin.x) / kBuildingBoxSize.x;
    f.y      = (0.5f * (d.lo.y + d.hi.y) - kBuildingBoxMin.y) / kBuildingBoxSize.y;
    f.z      = (0.5f * (d.lo.z + d.hi.z) - kBuildingBoxMin.z) / kBuildingBoxSize.z;
    f.radius = 0.45f / kBuildingBoxSize.x;  // reaches the corners of the duct, stays inside its walls
    f.reach  = 1.0f / kBuildingBoxSize.x;
    f.spread = 0.0f;
    f.speed  = 3.0f / (kBuildingBoxSize.x / static_cast<float>(grid.nx));
    f.response = 8.0f;
    p.fans[0]  = f;
    return p;
}

struct Method {
    const char*    name;
    PressureMethod method;
    int            count;  // cycles or iterations
};

void choose(GpuSolver& solver, const Method& m) {
    solver.pressure().method = m.method;
    if (m.method == PressureMethod::Multigrid) solver.pressure().cycles = m.count;
    else solver.params().jacobiIterations = m.count;
}

// Air through the section between cells i and i + 1 of the duct, m^3/s. The velocity on a face is the mean of the two cells,
// as in divergence.glsl, so with zero divergence this number is the same everywhere between two openings.
double flowAt(const std::vector<float>& u, const smoke::GridSize& g, const Duct& d, int i) {
    const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
    double sum = 0.0;
    for (int k = cellAt(d.lo.z, kBuildingBoxMin.z, h); k < cellAt(d.hi.z, kBuildingBoxMin.z, h); ++k)
        for (int j = cellAt(d.lo.y, kBuildingBoxMin.y, h); j < cellAt(d.hi.y, kBuildingBoxMin.y, h); ++j) {
            const std::size_t c = static_cast<std::size_t>(i) + static_cast<std::size_t>(g.nx + 2) *
                                  (static_cast<std::size_t>(j) + static_cast<std::size_t>(g.ny + 2) * static_cast<std::size_t>(k));
            sum += 0.5 * (double(u[4 * c]) + u[4 * (c + 1)]);
        }
    return sum * h * h * h;  // cells/s -> m/s, times the face
}

struct Flow {
    double mean = 0.0, least = 1e30, most = -1e30;
    void   add(double q, int count) {
        mean += q / count;
        least = std::min(least, q);
        most  = std::max(most, q);
    }
    double spread() const { return mean != 0.0 ? (most - least) / std::fabs(mean) : 0.0; }
};

// The flow of every section between the grille of the kitchen and the one of the store (the living room is closed), as the
// mean of many moments: in the rooms the air swirls, so the flow of one moment is up to some percent more or less.
struct Sections {
    int                 first = 0, last = 0;
    std::vector<double> flow;

    Sections(const smoke::GridSize& g, const Duct& d) {
        const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
        first = cellAt(d.grilles.front().to, kBuildingBoxMin.x, h) + 1;
        last  = cellAt(d.grilles.back().from, kBuildingBoxMin.x, h) - 2;
        flow.assign(static_cast<std::size_t>(last - first + 1), 0.0);
    }
    void add(const std::vector<float>& u, const smoke::GridSize& g, const Duct& d, int moments) {
        for (int i = first; i <= last; ++i) flow[static_cast<std::size_t>(i - first)] += flowAt(u, g, d, i) / moments;
    }
    // Only sections from metres a to b.
    Flow between(const smoke::GridSize& g, float a, float b) const {
        const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
        const int   from = std::max(first, cellAt(a, kBuildingBoxMin.x, h)), to = std::min(last, cellAt(b, kBuildingBoxMin.x, h));
        Flow f;
        for (int i = from; i <= to; ++i) f.add(flow[static_cast<std::size_t>(i - first)], to - from + 1);
        return f;
    }
    void print(const smoke::GridSize& g) const {
        const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
        for (int i = first; i <= last; i += 5)
            std::printf("      x = %6.2f m   Q = %7.4f m3/s\n", double(kBuildingBoxMin.x) + i * double(h), flow[static_cast<std::size_t>(i - first)]);
    }
};

struct Result {
    // quiet: at least kQuiet from the grilles and from the ends of the fan, where the force starts and stops at once and the
    // projection of a collocated grid leaves some divergence (GPU/README.md, section 13).
    Flow   supply, supplyAll, back, backAll;
    double speed = 0.0;  // m/s, mean over the section of the supply duct
    double difference() const { return std::fabs(supply.mean + back.mean) / std::fabs(supply.mean); }
};

constexpr float kQuiet = 1.0f;
constexpr float kFanAt = -3.0f, kFanReach = 1.0f;  // metres, x of the fan in the supply duct

Result run(const smoke::GridSize& grid, const Ventilation& v, const Method& m, const Options& o) {
    GpuSolver solver(grid, parameters(grid, false, true));
    choose(solver, m);
    solver.setObstacles(sealedBuilding(grid, v));
    constexpr int kEvery = 5;
    const int     moments = std::max(1, o.steps / 2 / kEvery);
    const Duct &  d = buildingDucts()[0], &e = buildingDucts()[1];
    Sections      supply(grid, d), back(grid, e);
    std::vector<float> u;
    for (int s = 1; s <= o.steps; ++s) {
        solver.step(kDt);
        if ((o.steps - s) % kEvery != 0 || (o.steps - s) / kEvery >= moments) continue;
        solver.downloadVelocity(u);
        supply.add(u, grid, d, moments);
        back.add(u, grid, e, moments);
    }
    if (o.profile) {
        std::printf("    %s, dovod:\n", m.name);
        supply.print(grid);
        std::printf("    %s, povrat:\n", m.name);
        back.print(grid);
    }
    Result r;
    r.supply    = supply.between(grid, kFanAt + kFanReach + kQuiet, d.grilles.back().from - kQuiet);
    r.supplyAll = supply.between(grid, -100.0f, 100.0f);
    r.back      = back.between(grid, e.grilles.front().to + kQuiet, e.grilles.back().from - kQuiet);
    r.backAll   = back.between(grid, -100.0f, 100.0f);
    r.speed     = r.supply.mean / double((d.hi.y - d.lo.y) * (d.hi.z - d.lo.z));
    return r;
}

bool checkFlow(const smoke::GridSize& grid, const Options& o) {
    Ventilation both;
    both.on = true;
    std::printf("1. protok, sve zatvoreno, %d koraka, prosjek druge polovine; raspon duz mirnog dijela (duz cijelog kanala)\n", o.steps);
    std::printf("   %-22s %8s %8s %9s   %-17s %-17s %s\n", "pritisak", "dovod", "povrat", "razlika", "raspon dovoda", "raspon povrata", "brzina");
    const Method methods[] = {{"kao u prozoru", PressureMethod::Multigrid, buildingCycles(grid)},
                              {"multigrid, 1 ciklus", PressureMethod::Multigrid, 1},
                              {"multigrid, 2 ciklusa", PressureMethod::Multigrid, 2},
                              {"multigrid, 4 ciklusa", PressureMethod::Multigrid, 4},
                              {"multigrid, 8 ciklusa", PressureMethod::Multigrid, 8},
                              {"SOR, 6 iteracija", PressureMethod::FromParams, 6},
                              {"SOR, 40 iteracija", PressureMethod::FromParams, 40}};
    Result window;  // the first one: the solver of the building window
    for (const Method& m : methods) {
        const Result r = run(grid, both, m, o);
        std::printf("   %-22s %8.4f %8.4f %7.2f %%   %5.2f %% (%5.2f %%) %5.2f %% (%5.2f %%) %5.2f m/s\n", m.name, r.supply.mean, r.back.mean,
                    100.0 * r.difference(), 100.0 * r.supply.spread(), 100.0 * r.supplyAll.spread(), 100.0 * r.back.spread(),
                    100.0 * r.backAll.spread(), r.speed);
        if (&m == methods) window = r;
        if (!o.all) break;
    }
    constexpr double kLimit = 0.05;
    const bool ok = window.supply.mean > 0.0 && window.supply.spread() < kLimit && window.back.spread() < kLimit && window.difference() < kLimit;
    std::printf("   prvi red: %s (granica %.0f %% za razliku i mirni dio)\n", ok ? "OK" : "NIJE PROSLO", 100.0 * kLimit);
    Ventilation one = both;
    one.open[1] = {false, false, false};
    const Result r = run(grid, one, methods[0], o);
    const bool small = std::fabs(r.supply.mean) < 0.05 * window.supply.mean;
    std::printf("2. povrat zatvoren: dovod %.4f m3/s, %.1f %% od %.4f  %s\n", r.supply.mean, 100.0 * r.supply.mean / window.supply.mean,
                window.supply.mean, small ? "OK" : "NIJE PROSLO");
    return ok && small;
}

// Walks through the air from inside each duct: with closed grilles it must stay inside, with open ones it must come out
// only in the rooms of those grilles.
bool checkGeometry(const smoke::GridSize& g) {
    const float h = kBuildingBoxSize.x / static_cast<float>(g.nx);
    const auto reached = [&](const smoke::ObstacleGrid& o, const Duct& from) {
        std::vector<char>      seen(static_cast<std::size_t>(g.nx + 2) * static_cast<std::size_t>(g.ny + 2) * static_cast<std::size_t>(g.nz + 2), 0);
        std::vector<std::array<int, 3>> todo;
        const auto visit = [&](int i, int j, int k) {
            if (i < 1 || j < 1 || k < 1 || i > g.nx || j > g.ny || k > g.nz || o.at(i, j, k) == CellType::Solid) return;
            char& s = seen[static_cast<std::size_t>(i) + static_cast<std::size_t>(g.nx + 2) * (static_cast<std::size_t>(j) + static_cast<std::size_t>(g.ny + 2) * static_cast<std::size_t>(k))];
            if (s) return;
            s = 1;
            todo.push_back({i, j, k});
        };
        visit(cellAt(from.lo.x, kBuildingBoxMin.x, h), cellAt(from.lo.y, kBuildingBoxMin.y, h), cellAt(from.lo.z, kBuildingBoxMin.z, h));
        std::size_t count = 0;
        while (!todo.empty()) {
            const auto [i, j, k] = todo.back();
            todo.pop_back();
            ++count;
            visit(i - 1, j, k); visit(i + 1, j, k); visit(i, j - 1, k); visit(i, j + 1, k); visit(i, j, k - 1); visit(i, j, k + 1);
        }
        const auto at = [&](float x, float y, float z) {
            return seen[static_cast<std::size_t>(cellAt(x, kBuildingBoxMin.x, h)) + static_cast<std::size_t>(g.nx + 2) *
                        (static_cast<std::size_t>(cellAt(y, kBuildingBoxMin.y, h)) + static_cast<std::size_t>(g.ny + 2) * static_cast<std::size_t>(cellAt(z, kBuildingBoxMin.z, h)))] != 0;
        };
        // One point in each room and one in the corridor.
        return std::pair{count, std::array<bool, 4>{at(-6.0f, 1.0f, -4.0f), at(0.0f, 1.0f, -4.0f), at(6.0f, 1.0f, -4.0f), at(0.0f, 1.0f, 0.0f)}};
    };
    bool ok = true;
    for (std::size_t n = 0; n < 2; ++n) {
        const Duct& d = buildingDucts()[n];
        Ventilation v;
        v.on   = true;
        v.open = {};
        const auto expected = static_cast<std::size_t>(std::lround((d.hi.x - d.lo.x) / h) * std::lround((d.hi.y - d.lo.y) / h) * std::lround((d.hi.z - d.lo.z) / h));
        ok = reached(sealedBuilding(g, v), d).first == expected && ok;
        for (std::size_t r = 0; r < 3; ++r) {
            v.open          = {};
            v.open[n][r]    = true;
            const auto rooms = reached(sealedBuilding(g, v), d).second;
            for (std::size_t s = 0; s < 4; ++s) ok = rooms[s] == (s == r) && ok;
        }
    }
    std::printf("3. geometrija: zatvoren kanal ne propusta, svaka resetka vodi samo u svoju sobu  %s\n", ok ? "OK" : "NIJE PROSLO");
    return ok;
}

// Sum of the density in the kitchen, the living room and the store, without the ducts themselves.
std::array<double, 3> smokeInRooms(const GpuSolver& solver) {
    const smoke::DensityView v = solver.density();
    const float h = kBuildingBoxSize.x / static_cast<float>(v.nx);
    std::array<double, 3> sum{};
    for (int k = 0; k < v.nz; ++k)
        for (int j = 0; j < v.ny; ++j)
            for (int i = 0; i < v.nx; ++i) {
                const Vec3 p{kBuildingBoxMin.x + (float(i) + 0.5f) * h, (float(j) + 0.5f) * h, kBuildingBoxMin.z + (float(k) + 0.5f) * h};
                if (p.y > 3.0f || p.z < -8.4f || p.z > -1.4f || std::fabs(p.x) > 10.8f) continue;
                bool inside = false;
                for (const Duct& d : buildingDucts())
                    inside = inside || (p.x > d.lo.x && p.x < d.hi.x && p.y > d.lo.y - kDuctWall && p.z > d.lo.z && p.z < d.hi.z);
                if (inside) continue;
                sum[p.x < -3.6f ? 0 : p.x < 3.6f ? 1 : 2] += v.origin[i + v.strideJ * j + v.strideK * k];
            }
    return sum;
}

bool checkSmoke(const smoke::GridSize& grid, const Options& o) {
    std::printf("4. dim iz kuhinje, sva vrata i prozori zatvoreni, %d koraka\n   %-22s %10s %10s %10s\n", o.steps, "", "kuhinja", "dnevna", "ostava");
    std::array<double, 3> with{}, without{};
    for (const bool ducts : {false, true}) {
        Ventilation v;
        v.on = ducts;
        GpuSolver solver(grid, parameters(grid, true, ducts));
        choose(solver, {"", PressureMethod::Multigrid, buildingCycles(grid)});
        solver.setObstacles(sealedBuilding(grid, v));
        for (int s = 0; s < o.steps; ++s) solver.step(kDt);
        const auto rooms = smokeInRooms(solver);
        (ducts ? with : without) = rooms;
        std::printf("   %-22s %10.1f %10.4f %10.1f\n", ducts ? "s kanalom" : "bez kanala", rooms[0], rooms[1], rooms[2]);
    }
    const bool ok = with[2] > 0.0 && without[2] == 0.0 && with[1] <= 1e-6 * with[2];
    std::printf("   %s\n", ok ? "OK" : "NIJE PROSLO");
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    Options o;
    for (int a = 1; a < argc; a += 2) {
        const std::string name = argv[a], value = a + 1 < argc ? argv[a + 1] : "";
        bool known = true;
        if (name == "--celija") known = (o.cell = static_cast<float>(std::atof(value.c_str()))) >= 0.05f && o.cell <= 0.1f;
        else if (name == "--koraci") known = (o.steps = std::atoi(value.c_str())) > 0;
        else if (name == "--sve" && (value == "da" || value == "ne")) o.all = value == "da";
        else if (name == "--profil" && (value == "da" || value == "ne")) o.profile = value == "da";
        else known = false;
        if (!known) {
            std::printf("Nepoznata opcija ili vrijednost: %s %s\nsmoke_gpu_duct [--celija 0.1] [--koraci 900] [--sve da|ne] [--profil da|ne]\n", name.c_str(), value.c_str());
            return 1;
        }
    }
    smoke::gpu::GpuContext context;
    std::string error;
    if (!context.create(error)) {
        std::printf("GRESKA: %s\n", error.c_str());
        return 2;
    }
    try {
        const smoke::GridSize grid = buildingGrid(o.cell);
        std::printf("kanal u zgradi | %dx%dx%d | put %s\n", grid.nx, grid.ny, grid.nz, pathName(smoke::gpu::bestPath()));
        bool ok = checkFlow(grid, o);
        ok = checkGeometry(grid) && ok;
        ok = checkSmoke(grid, o) && ok;
        std::printf(ok ? "OK\n" : "NIJE PROSLO.\n");
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::printf("GRESKA: %s\n", e.what());
        return 1;
    }
}
