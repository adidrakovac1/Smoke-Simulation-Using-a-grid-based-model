// smoke_gpu_compare (G3, GPU/README.md): runs the same scenario on the CPU reference (Solver/) and on the GPU and
// prints how far apart the results are, and how long a step takes on each.
//
//   smoke_gpu_compare [--koraci N] [--mreza N] [--put compute|fragment] [--scena zgrada] [--sor cpu|gpu] [--faze ne|cekanje|upiti] [--pakovano da|ne] [--samo cpu|gpu] [--kopija ne|da] [--prepreke dio|cijele] [--spojeno da|ne]
//                     [--kanal ne|kruzenje|odvod] [--uglovi ne|da] [--pritisak cpu|multigrid]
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
// --kopija da: also the time of copying the density from the GPU to the CPU after every step, and S with it. Default: ne.
// --prepreke cijele: setObstacles on the whole grid, the version before D38.
// --kanal kruzenje|odvod: the building with the ventilation ducts (D43), their fan, friction, cooling and temperature readings.
// --uglovi da: the rule for the corners of obstacles (D44) without the ducts, which always use it. --pritisak multigrid: the solver of
// the window (D30). These three exist only on the GPU, so they need --scena zgrada --samo gpu.
// S is of the step only. Where obstacles change while the scene runs, setObstacles is measured too, and S with it.
// Accuracy: the relative L1 difference after step 10 must be at most kMaxL1. Later steps are only printed, because the
// flow amplifies rounding. Not checked with --sor gpu where there are obstacles: that rule differs from the CPU on purpose.
// Every scenario switches on other parts of the step, so a difference points to the stage that causes it.
// Exit codes: 0 = finished, every value is finite and L1 is within the limit, 1 = error, wrong option, NaN/Inf
// or L1 over the limit, 2 = no OpenGL 4.1+.

#include "Building.h"
#include "smokegpu/GpuContext.h"
#include "smokegpu/GpuSolver.h"

#include "smoke/SmokeSolver.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <functional>
#include <iterator>
#include <numeric>
#include <string>
#include <system_error>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

// Limit for the relative L1 difference of the density after step kCheckedStep. Measured there: at most 1.5e-6 on PC-1
// (fragment) and 1.3e-6 on PC-2 (compute), both in the building.
constexpr int    kCheckedStep = 10;
constexpr double kMaxL1       = 1e-5;

struct Scenario {
    const char*        name;
    smoke::SmokeParams params;
    // Obstacles before step n (n = 0: before the first); returns false when nothing changes.
    std::function<bool(int, smoke::ObstacleGrid&)> obstacles;
    std::function<void(smoke::gpu::GpuSolver&)>    prepareGpu = {};  // what only the GPU version has; may be empty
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

double mean(const std::vector<double>& v) {
    return v.empty() ? 0.0 : std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size());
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
         bool withCpu, bool withGpu, bool withCopy, bool byRegion, bool fused) {
    smoke::SolverConfig config;
    config.grid    = grid;
    config.params  = scenario.params;
    config.backend = smoke::Backend::CpuParallel;  // bit-identical to Serial for any number of threads (D19)
    smoke::SmokeSolver    cpu(config);
    smoke::gpu::GpuSolver gpu(grid, scenario.params, path);
    gpu.pressure() = pressure;
    gpu.setObstaclesByRegion(byRegion);
    gpu.setFusedPasses(fused);
    if (scenario.prepareGpu) scenario.prepareGpu(gpu);
    const bool waits = timing == smoke::gpu::StageTiming::Wait, queries = timing == smoke::gpu::StageTiming::Queries;
    gpu.setStageTiming(waits ? smoke::gpu::StageTiming::Off : timing);

    std::printf("\n%s | %dx%dx%d, %d koraka\n", scenario.name, grid.nx, grid.ny, grid.nz, steps);
    std::vector<double> cpuMs, gpuMs, phaseMs[kPhases], phaseSum;
    std::vector<double> cpuObstacleMs, gpuObstacleMs, copyMs;
    const bool checkable = withCpu && withGpu && !(pressure.sorSkipsSolids && scenario.obstacles);
    bool       accurate  = true;
    Difference d;
    for (int step = 0; step < steps; ++step) {
        smoke::ObstacleGrid obstacles(grid);
        if (scenario.obstacles && scenario.obstacles(step, obstacles)) {
            // The first call only sets the scene up; the later ones also fill the cells that an obstacle has left.
            if (withCpu) {
                const auto start = Clock::now();
                cpu.setObstacles(obstacles);
                if (step > 0) cpuObstacleMs.push_back(msSince(start));
            }
            if (withGpu) {
                gpu.finish();
                const auto start = Clock::now();
                gpu.setObstacles(obstacles);
                gpu.finish();
                if (step > 0) gpuObstacleMs.push_back(msSince(start));
            }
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
        if (withCopy) {
            const auto start = Clock::now();
            gpu.density();
            copyMs.push_back(msSince(start));
        }
        if (withCpu && (step == 0 || step == kCheckedStep - 1 || step == steps - 1)) {
            d = compare(cpu.density(), gpu.density());
            std::printf("  korak %4d: max gustina %.4g, najveca razlika %.3g, relativna L1 razlika %.3g\n", step + 1,
                        d.maxCpu, d.maxAbs, d.l1);
            if (checkable && step == kCheckedStep - 1) accurate = d.l1 <= kMaxL1;  // false for NaN too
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
    else std::printf("  samo korak (medijan): CPU %.2f ms s %d niti, GPU %.2f ms (sa cekanjem GPU-a), S = %.2f\n", c,
                cpu.threadCount(), g, g > 0.0 ? c / g : 0.0);
    // Mean, not median: only the calls in which an obstacle leaves a cell do all of the work.
    const double cpuObstacle = mean(cpuObstacleMs), gpuObstacle = mean(gpuObstacleMs), copy = median(warm(copyMs));
    if (!cpuObstacleMs.empty() || !gpuObstacleMs.empty()) {
        std::printf("  setObstacles (prosjek, %zu poziva):", std::max(cpuObstacleMs.size(), gpuObstacleMs.size()));
        if (withCpu) std::printf(" CPU %.2f ms", cpuObstacle);
        if (withGpu) std::printf(" GPU %.2f ms", gpuObstacle);
        if (withCpu && withGpu) std::printf(", S koraka s preprekama = %.2f", (c + cpuObstacle) / (g + gpuObstacle));
        std::printf("\n");
    }
    if (!copyMs.empty()) {
        std::printf("  kopija gustine na CPU (medijan): %.2f ms", copy);
        if (withCpu) std::printf(", S koraka s kopijom = %.2f", c / (g + copy));
        std::printf("\n");
    }
    if (!phaseSum.empty()) {
        const double sum = median(warm(phaseSum));
        std::printf("  GPU po fazama (medijan):\n");
        for (std::size_t p = 0; p < kPhases; ++p) {
            const double ms = median(warm(phaseMs[p]));
            std::printf("    %-26s %8.3f ms %5.1f %%\n", kPhaseNames[p], ms, sum > 0.0 ? 100.0 * ms / sum : 0.0);
        }
        std::printf("    %-26s %8.3f ms, to je %.1f %% cijelog koraka\n", "zbir faza", sum, g > 0.0 ? 100.0 * sum / g : 0.0);
    }
    if (!accurate)
        std::printf("  GRESKA: relativna L1 razlika na koraku %d je veca od granice %.0e\n", kCheckedStep, kMaxL1);
    else if (checkable && steps < kCheckedStep)
        std::printf("  tacnost nije provjerena: treba bar %d koraka\n", kCheckedStep);
    return accurate && a.nonFiniteCells == 0 && b.nonFiniteCells == 0;
}

Scenario buildingScenario(int steps, const smoke::scenes::Ventilation& ventilation, bool corners) {
    namespace building = smoke::scenes;
    const smoke::GridSize grid = building::buildingGrid(0.1f);
    Scenario s{!ventilation.on ? "zgrada (pozar, vrata se zatvaraju)" : ventilation.outside ? "zgrada s kanalom, odvod napolje" : "zgrada s kanalom, kruzenje", {}, {}, {}};
    building::BuildingState start;
    start.ventilation = ventilation;
    building::buildingParams(start, grid, s.params);
    s.prepareGpu = [grid, ventilation, corners](smoke::gpu::GpuSolver& gpu) {
        gpu.setCornersByAxis(corners || ventilation.on);
        gpu.ducts() = building::buildingDuctAir(ventilation, grid);
        gpu.setProbes(building::buildingFuses(ventilation, grid));
    };
    s.obstacles = [grid, steps, dt = s.params.dt, state = start, moving = false](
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

struct Options {
    int         steps = 100, n = 64;
    bool        building = false, withCpu = true, withGpu = true, withCopy = false, byRegion = true, fused = true, corners = false;
    smoke::scenes::Ventilation ventilation;
    std::string path;  // empty: the best one of this computer
    smoke::gpu::PressureSettings pressure;
    smoke::gpu::StageTiming      timing = smoke::gpu::StageTiming::Off;
};

// A misspelt option or value is an error: otherwise the program would quietly measure something else.
bool readOptions(int argc, char** argv, Options& o) {
    o.pressure.sorSkipsSolids = false;
    for (int a = 1; a < argc; a += 2) {
        const std::string name = argv[a];
        if (a + 1 == argc) {
            std::printf("GRESKA: opcija %s je nepoznata ili nema vrijednost\n", name.c_str());
            return false;
        }
        const std::string value = argv[a + 1];
        const auto either = [&](const char* yes, const char* no, bool& out) {
            out = value == yes;
            return out || value == no;
        };
        const auto number = [&](int least, int& out) {
            const char* const end = value.data() + value.size();
            const auto [stop, error] = std::from_chars(value.data(), end, out);
            return error == std::errc{} && stop == end && out >= least;
        };
        bool ok = false;
        if (name == "--koraci") ok = number(1, o.steps);
        else if (name == "--mreza") ok = number(8, o.n);
        else if (name == "--put") {
            ok     = value == "compute" || value == "fragment";
            o.path = value;
        }
        else if (name == "--scena") ok = o.building = value == "zgrada";
        else if (name == "--sor") ok = either("gpu", "cpu", o.pressure.sorSkipsSolids);
        else if (name == "--pakovano") ok = either("da", "ne", o.pressure.packedSor);
        else if (name == "--kopija") ok = either("da", "ne", o.withCopy);
        else if (name == "--prepreke") ok = either("dio", "cijele", o.byRegion);
        else if (name == "--spojeno") ok = either("da", "ne", o.fused);
        else if (name == "--uglovi") ok = either("da", "ne", o.corners);
        else if (name == "--pritisak") {
            ok = value == "cpu" || value == "multigrid";
            o.pressure.method = value == "multigrid" ? smoke::gpu::PressureMethod::Multigrid : smoke::gpu::PressureMethod::FromParams;
            o.pressure.cycles = smoke::scenes::buildingCycles(smoke::scenes::buildingGrid(0.1f));
        }
        else if (name == "--kanal") {
            ok = value == "ne" || value == "kruzenje" || value == "odvod";
            o.ventilation.on     = value != "ne";
            o.ventilation.damper = smoke::scenes::Damper::Open;  // nothing closes in the middle of a measurement
            o.ventilation.setExhaust(value == "odvod");
        }
        else if (name == "--samo") {
            ok = either("cpu", "gpu", o.withCpu);
            o.withGpu = !o.withCpu;
        }
        else if (name == "--faze") {
            ok = value == "ne" || value == "cekanje" || value == "upiti";
            o.timing = value == "cekanje" ? smoke::gpu::StageTiming::Wait
                       : value == "upiti" ? smoke::gpu::StageTiming::Queries
                                          : smoke::gpu::StageTiming::Off;
        }
        else {
            std::printf("GRESKA: nepoznata opcija %s\n", name.c_str());
            return false;
        }
        if (!ok) {
            std::printf("GRESKA: pogresna vrijednost %s za %s\n", value.c_str(), name.c_str());
            return false;
        }
    }
    if (o.withCopy && !o.withGpu) {
        std::printf("GRESKA: --kopija da trazi GPU, a zadano je --samo cpu\n");
        return false;
    }
    const bool gpuOnly = o.ventilation.on || o.corners || o.pressure.method == smoke::gpu::PressureMethod::Multigrid;
    if (gpuOnly && (o.withCpu || !o.building)) {
        std::printf("GRESKA: --kanal, --uglovi i --pritisak multigrid traze --scena zgrada --samo gpu\n");
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    Options o;
    if (!readOptions(argc, argv, o)) return 1;
    smoke::gpu::GpuContext context;
    std::string            error;
    if (!context.create(error)) {
        std::printf("GRESKA: %s\n", error.c_str());
        return 2;
    }
    const smoke::gpu::GpuPath path = o.path == "compute"    ? smoke::gpu::GpuPath::Compute
                                     : o.path == "fragment" ? smoke::gpu::GpuPath::Fragment
                                                            : smoke::gpu::bestPath();
    std::printf("%s | OpenGL %s | put %s\n", context.info().renderer.c_str(), context.info().version.c_str(),
                smoke::gpu::pathName(path));
    const auto runOne = [&](const Scenario& s, const smoke::GridSize& grid) {
        return run(s, grid, o.steps, path, o.pressure, o.timing, o.withCpu, o.withGpu, o.withCopy, o.byRegion, o.fused);
    };
    try {
        if (o.building) return runOne(buildingScenario(o.steps, o.ventilation, o.corners), smoke::scenes::buildingGrid(0.1f)) ? 0 : 1;
        bool ok = true;
        for (const Scenario& s : scenarios()) ok = runOne(s, smoke::GridSize{o.n, o.n, o.n}) && ok;
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::printf("GRESKA: %s\n", e.what());
        return 1;
    }
}
