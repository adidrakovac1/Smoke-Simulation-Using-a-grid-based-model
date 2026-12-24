// smoke_gpu_compare (G3, GPU/README.md): runs the same scenario on the CPU reference (Solver/) and on the GPU and
// prints how far apart the results are, and how long a step takes on each.
//
//   smoke_gpu_compare [--koraci N] [--mreza N] [--put compute|fragment] [--scena zgrada] [--sor cpu|gpu] [--faze ne|cekanje|upiti] [--pakovano da|ne] [--samo cpu|gpu]
//
// --scena zgrada runs only the building (D31) on its own grid; its fire door starts to close after a third of the steps.
// --sor gpu: red-black SOR as the GPU version really runs it, without the solid cells (D32). The default here is the rule
// of the CPU, so that both compute the same thing and a difference means an error.
// --faze cekanje: also the time of the parts of a GPU step. Every second step waits for the GPU after each part; the
// steps between them are ordinary, so the sum of the parts can be checked against them. --faze upiti: the same from timer
// queries, which do not add up on the Apple M4 (GPU-006). Default: ne, nothing inside the step is measured.
// --samo cpu|gpu: only one of the two runs, so there is no comparison. When they take turns, each step also depends on what
// the other did just before (GPU-007), so S is computed from two separate runs with this option.
// --pakovano ne: red-black SOR on full textures, the version before D36.
// Every scenario switches on other parts of the step, so a difference points to the stage that causes it.
// Exit codes: 0 = finished and every value is finite, 1 = error or NaN/Inf, 2 = no OpenGL 4.1+.

#include "Building.h"
#include "smokegpu/GpuContext.h"
#include "smokegpu/GpuSolver.h"

#include "smoke/SmokeSolver.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

struct Scenario {
    const char*        name;
    smoke::SmokeParams params;
    // Obstacles before step n (n = 0: before the first); returns false when nothing changes.
    std::function<bool(int, smoke::ObstacleGrid&)> obstacles;
};

void fillBox(smoke::ObstacleGrid& g, float x0, float x1, float y0, float y1, float z0, float z1, smoke::CellType type,
             bool moving = false) {
    const smoke::GridSize s = g.size();
    const auto cell = [](float x, int n) { return std::clamp(1 + static_cast<int>(x * static_cast<float>(n)), 1, n); };
    for (int k = cell(z0, s.nz); k <= cell(z1, s.nz); ++k)
        for (int j = cell(y0, s.ny); j <= cell(y1, s.ny); ++j)
            for (int i = cell(x0, s.nx); i <= cell(x1, s.nx); ++i) {
                g.set(i, j, k, type);
                if (moving) g.setMoving(i, j, k);
            }
}

std::vector<Scenario> scenarios() {
    using smoke::CellType;
    std::vector<Scenario> list;
    const smoke::SmokeParams reference;
    list.push_back({"referenca (Jacobi 40)", reference, {}});

    smoke::SmokeParams scene = reference;  // the settings of the visualization (SolverSetup.h, D20)
    scene.pressureSolver    = smoke::PressureSolver::RedBlackGaussSeidel;
    scene.sorOmega          = 1.5f;
    scene.jacobiIterations  = 6;
    scene.warmStartPressure = true;
    list.push_back({"red-black SOR, topli start", scene, {}});

    smoke::SmokeParams house = scene;
    house.source.softEdge  = 0.5f;
    house.extraSourceCount = 1;
    house.extraSources[0]  = house.source;
    house.extraSources[0].x = 0.25f;
    house.fanCount = 1;
    house.fans[0].x = 0.2f;
    house.fans[0].y = 0.4f;
    house.fans[0].speed    = 20.0f;
    house.fans[0].response = 4.0f;
    house.fans[0].spread   = 0.2f;
    house.fans[0].blockedBySolids = true;
    house.fadeRate  = 0.05f;
    house.fadeFloor = 0.001f;
    const auto walls = [](smoke::ObstacleGrid& g) {
        fillBox(g, 0.0f, 0.99f, 0.6f, 0.65f, 0.0f, 0.5f, CellType::Solid);    // a shelf that touches three walls
        fillBox(g, 0.45f, 0.55f, 0.3f, 0.4f, 0.45f, 0.55f, CellType::Solid);  // a block above the source
        fillBox(g, 0.1f, 0.3f, 0.7f, 0.75f, 0.55f, 0.9f, CellType::Porous);
        fillBox(g, 0.9f, 0.99f, 0.0f, 0.99f, 0.0f, 0.99f, CellType::Outflow);
        g.porousDrag          = 5.0f;
        g.porousDensityFilter = 1.0f;
        g.outflowRate         = 4.0f;
    };
    list.push_back({"prepreke, ventilator, 2 izvora", house, [walls](int step, smoke::ObstacleGrid& g) {
                        if (step == 0) walls(g);
                        return step == 0;
                    }});
    list.push_back({"pomicna prepreka", house, [walls, dt = house.dt](int step, smoke::ObstacleGrid& g) {
                        walls(g);
                        const float x = 0.2f + 0.004f * static_cast<float>(step);
                        fillBox(g, x, x + 0.12f, 0.1f, 0.25f, 0.4f, 0.6f, CellType::Solid, true);
                        g.bodyVelocity[0] = 0.004f * static_cast<float>(g.size().nx) / dt;
                        return true;
                    }});
    return list;
}

double msSince(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

double median(std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    return v.size() % 2 ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
}

/// GPU time of the parts of a step. The solver joins divergence, pressure and gradient into one stage; the pressure
/// iterations are separated here again.
constexpr const char* kPhaseNames[] = {"izvori", "sile", "advekcija brzine", "divergencija + gradijent", "pritisak",
                                       "advekcija dima i toplote"};
constexpr std::size_t kPhases = std::size(kPhaseNames);

std::array<double, kPhases> phases(const smoke::StepTimings& t, int iterations) {
    const double pressure = t.jacobiIterationMs * iterations;
    return {t[smoke::Stage::Sources],  t[smoke::Stage::Forces], t[smoke::Stage::AdvectVelocity],
            t[smoke::Stage::Project] - pressure, pressure, t[smoke::Stage::AdvectScalars]};
}

struct Difference {
    double maxCpu = 0.0, maxAbs = 0.0, l1 = 0.0;  // l1: sum |gpu - cpu| / sum |cpu|
};

Difference compare(const smoke::DensityView& a, const smoke::DensityView& b) {
    Difference d;
    double sum = 0.0, sumCpu = 0.0;
    for (int k = 0; k < a.nz; ++k)
        for (int j = 0; j < a.ny; ++j)
            for (int i = 0; i < a.nx; ++i) {
                const double x = a.origin[i + a.strideJ * j + a.strideK * k];
                const double y = b.origin[i + b.strideJ * j + b.strideK * k];
                d.maxCpu = std::max(d.maxCpu, std::fabs(x));
                d.maxAbs = std::max(d.maxAbs, std::fabs(x - y));
                sum += std::fabs(x - y);
                sumCpu += std::fabs(x);
            }
    d.l1 = sumCpu > 0.0 ? sum / sumCpu : sum;
    return d;
}

bool run(const Scenario& scenario, const smoke::GridSize& grid, int steps, smoke::gpu::GpuPath path,
         const smoke::gpu::PressureSettings& pressure, smoke::gpu::StageTiming timing,
         bool withCpu, bool withGpu) {
    smoke::SolverConfig config;
    config.grid    = grid;
    config.params  = scenario.params;
    config.backend = smoke::Backend::CpuParallel;  // bit-identical to Serial for any number of threads (D19)
    smoke::SmokeSolver    cpu(config);
    smoke::gpu::GpuSolver gpu(grid, scenario.params, path);
    gpu.pressure() = pressure;
    const bool waits = timing == smoke::gpu::StageTiming::Wait, queries = timing == smoke::gpu::StageTiming::Queries;
    gpu.setStageTiming(waits ? smoke::gpu::StageTiming::Off : timing);

    std::printf("\n%s | %dx%dx%d, %d koraka\n", scenario.name, grid.nx, grid.ny, grid.nz, steps);
    std::vector<double> cpuMs, gpuMs, phaseMs[kPhases], phaseSum;
    Difference d;
    for (int step = 0; step < steps; ++step) {
        smoke::ObstacleGrid obstacles(grid);
        if (scenario.obstacles && scenario.obstacles(step, obstacles)) {
            cpu.setObstacles(obstacles);
            gpu.setObstacles(obstacles);
        }
        gpu.finish();
        if (withCpu) {
            const auto cpuStart = Clock::now();
            cpu.step();
            cpuMs.push_back(msSince(cpuStart));
        }
        if (!withGpu) continue;
        const bool waitStep = waits && step % 2 == 1;
        if (waits) gpu.setStageTiming(waitStep ? smoke::gpu::StageTiming::Wait : smoke::gpu::StageTiming::Off);
        const auto gpuStart = Clock::now();
        gpu.step();
        gpu.finish();
        if (!waitStep) gpuMs.push_back(msSince(gpuStart));
        if (waitStep || (queries && step > 0)) {  // with queries a step collects the times of the step before it
            const auto parts = phases(gpu.lastTimings(), scenario.params.jacobiIterations);
            for (std::size_t p = 0; p < kPhases; ++p) phaseMs[p].push_back(parts[p]);
            phaseSum.push_back(gpu.lastTimings().total());
        }
        if (withCpu && (step == 0 || step == 9 || step == steps - 1)) {
            d = compare(cpu.density(), gpu.density());
            std::printf("  korak %4d: max gustina %.4g, najveca razlika %.3g, relativna L1 razlika %.3g\n", step + 1,
                        d.maxCpu, d.maxAbs, d.l1);
        }
    }
    const smoke::Diagnostics a = cpu.diagnostics(), b = gpu.diagnostics();  // zeros for the one that did not run
    std::printf("  %-8s %14s %12s %14s %14s %14s %6s\n", "", "masa", "max brzina", "max|div| pr.", "max|div| po.",
                "ostatak", "NaN");
    for (const auto& [name, x] : {std::pair{"CPU", a}, std::pair{"GPU", b}})
        std::printf("  %-8s %14.6g %12.6g %14.6g %14.6g %14.6g %6lld\n", name, x.totalMass, x.maxSpeed, x.maxDivBefore,
                    x.maxDivAfter, x.poissonResidual, x.nonFiniteCells);
    // The first steps include the driver's one-time work, so they are left out.
    const auto warm = [](std::vector<double> v) {
        v.erase(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 5));
        return v;
    };
    const double c = median(warm(cpuMs)), g = median(warm(gpuMs));
    if (!withCpu || !withGpu)
        std::printf("  korak (medijan), samo %s: %.2f ms\n", withCpu ? "CPU" : "GPU", withCpu ? c : g);
    else std::printf("  korak (medijan): CPU %.2f ms s %d niti, GPU %.2f ms (sa cekanjem GPU-a), S = %.2f\n", c,
                cpu.threadCount(), g, g > 0.0 ? c / g : 0.0);
    if (!phaseSum.empty()) {
        const double sum = median(warm(phaseSum));
        std::printf("  GPU po fazama (medijan):\n");
        for (std::size_t p = 0; p < kPhases; ++p) {
            const double ms = median(warm(phaseMs[p]));
            std::printf("    %-26s %8.3f ms %5.1f %%\n", kPhaseNames[p], ms, sum > 0.0 ? 100.0 * ms / sum : 0.0);
        }
        std::printf("    %-26s %8.3f ms, to je %.1f %% cijelog koraka\n", "zbir faza", sum, g > 0.0 ? 100.0 * sum / g : 0.0);
    }
    return a.nonFiniteCells == 0 && b.nonFiniteCells == 0;
}

Scenario buildingScenario(int steps) {
    namespace building = smoke::scenes;
    const smoke::GridSize grid = building::buildingGrid(0.1f);
    Scenario s{"zgrada (pozar, vrata se zatvaraju)", {}, {}};
    building::buildingParams({}, grid, s.params);
    s.obstacles = [grid, steps, dt = s.params.dt, state = building::BuildingState{}, moving = false](
                      int step, smoke::ObstacleGrid& g) mutable {
        if (step == steps / 3) state.doorGoal = 0.0f;
        const float velocity = building::moveBuildingDoor(state, dt);
        const bool  changed  = step == 0 || velocity != 0.0f || moving;  // once more after it has stopped
        moving = velocity != 0.0f;
        if (!changed) return false;
        building::buildingObstacles(state, grid, g);
        building::addBuildingDoor(state, velocity, g);
        return true;
    };
    return s;
}

} // namespace

int main(int argc, char** argv) {
    int         steps = 100, n = 64;
    bool        building = false, withCpu = true, withGpu = true;
    smoke::gpu::PressureSettings pressure;
    pressure.sorSkipsSolids = false;
    auto        timing = smoke::gpu::StageTiming::Off;
    std::string wantedPath;
    for (int a = 1; a + 1 < argc; a += 2) {
        if (std::strcmp(argv[a], "--koraci") == 0) steps = std::max(1, std::atoi(argv[a + 1]));
        else if (std::strcmp(argv[a], "--mreza") == 0) n = std::max(8, std::atoi(argv[a + 1]));
        else if (std::strcmp(argv[a], "--put") == 0) wantedPath = argv[a + 1];
        else if (std::strcmp(argv[a], "--scena") == 0) building = std::strcmp(argv[a + 1], "zgrada") == 0;
        else if (std::strcmp(argv[a], "--sor") == 0) pressure.sorSkipsSolids = std::strcmp(argv[a + 1], "gpu") == 0;
        else if (std::strcmp(argv[a], "--samo") == 0) {
            withCpu = std::strcmp(argv[a + 1], "gpu") != 0;
            withGpu = std::strcmp(argv[a + 1], "cpu") != 0;
        }
        else if (std::strcmp(argv[a], "--pakovano") == 0) pressure.packedSor = std::strcmp(argv[a + 1], "ne") != 0;
        else if (std::strcmp(argv[a], "--faze") == 0) {
            if (std::strcmp(argv[a + 1], "cekanje") == 0) timing = smoke::gpu::StageTiming::Wait;
            if (std::strcmp(argv[a + 1], "upiti") == 0) timing = smoke::gpu::StageTiming::Queries;
        }
    }
    smoke::gpu::GpuContext context;
    std::string            error;
    if (!context.create(error)) {
        std::printf("GRESKA: %s\n", error.c_str());
        return 2;
    }
    const smoke::gpu::GpuPath path = wantedPath == "compute"    ? smoke::gpu::GpuPath::Compute
                                     : wantedPath == "fragment" ? smoke::gpu::GpuPath::Fragment
                                                                : smoke::gpu::bestPath();
    std::printf("%s | OpenGL %s | put %s\n", context.info().renderer.c_str(), context.info().version.c_str(),
                smoke::gpu::pathName(path));
    try {
        if (building) return run(buildingScenario(steps), smoke::scenes::buildingGrid(0.1f), steps, path, pressure, timing, withCpu, withGpu) ? 0 : 1;
        bool ok = true;
        for (const Scenario& s : scenarios()) ok = run(s, smoke::GridSize{n, n, n}, steps, path, pressure, timing, withCpu, withGpu) && ok;
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::printf("GRESKA: %s\n", e.what());
        return 1;
    }
}
