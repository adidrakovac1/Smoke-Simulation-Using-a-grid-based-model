// smoke_gpu_pressure (G5, D30): how fast do Jacobi, red-black SOR and multigrid get rid of the error in the pressure?
//
//   smoke_gpu_pressure [--scena kutija|kuca|zgrada] [--mreza N] [--koraci N] [--ponavljanja N] [--put compute|fragment]
//                      [--omega X] [--pre N] [--post N] [--najgrublja N] [--sor gpu|cpu]
//
// --sor cpu: red-black SOR also relaxes the cells inside obstacles, as the CPU solver does (D32).
//
// The flow develops for a number of steps; then the pressure equation of the last step is solved again from p = 0
// with every method and a growing amount of work. All rows therefore have the same input. One warm-up, then N repeats.
// Output is CSV: method, work, residual (rms, max, rms relative to p = 0), milliseconds (median, min, max).

#include "Building.h"
#include "smokegpu/GpuContext.h"
#include "smokegpu/GpuSolver.h"

#include "smoke/ObjLoader.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace smoke::gpu;

// The house of Integration/src/HouseScene.cpp without furniture: 14.4 x 3 x 11.4 m with cells of 7.5 cm, a source
// and a fan in the living room, open windows, open air around the walls.
void setUpHouse(smoke::GridSize& grid, smoke::SmokeParams& p, smoke::ObstacleGrid& obstacles) {
    const float h = 0.075f, lo[3] = {-7.2f, 0.0f, -5.7f}, size[3] = {14.4f, 3.0f, 11.4f};
    grid = {192, 40, 152};
    p.buoyancyBeta = 30.0f;
    p.dt           = 1.0f / 15.0f;
    p.source.x = (-1.2f - lo[0]) / size[0];
    p.source.y = 0.25f / size[1];
    p.source.z = (-2.6f - lo[2]) / size[2];
    p.source.radius      = 0.25f / size[0];
    p.source.densityRate = 25.0f;
    p.source.softEdge    = 0.7f;
    p.fanCount = 1;
    smoke::SmokeFan& fan = p.fans[0];
    fan.x = (-2.3f - lo[0]) / size[0];
    fan.y = 1.1f / size[1];
    fan.z = (-3.0f - lo[2]) / size[2];
    fan.radius = 0.3f / size[0];
    fan.reach  = 6.0f / size[0];
    fan.spread = 0.2f;
    fan.speed  = 3.0f / h;
    fan.response = 4.0f;
    fan.blockedBySolids = true;

    obstacles.resize(grid);
    for (int k = 1; k <= grid.nz; ++k)
        for (int i = 1; i <= grid.nx; ++i) {
            const float x = lo[0] + (static_cast<float>(i) - 0.5f) * h, z = lo[2] + (static_cast<float>(k) - 0.5f) * h;
            if (std::max({-6.0f - x, x - 6.0f, -4.5f - z, z - 4.5f}) < 0.65f) continue;
            for (int j = 1; j <= grid.ny; ++j) obstacles.set(i, j, k, smoke::CellType::Outflow);
        }
    obstacles.outflowRate = 3.0f;
    for (const char* file : {"house_inner_walls.obj", "house_shell.obj"}) {
        smoke::TriangleMesh mesh;
        std::string         error;
        if (!smoke::loadObj(std::string(SMOKE_HOUSE_DIR) + "/" + file, mesh, &error)) throw std::runtime_error(error);
        for (std::size_t n = 0; n < mesh.positions.size(); ++n)
            mesh.positions[n] = (mesh.positions[n] - lo[n % 3]) / size[n % 3];
        smoke::voxelize(mesh, smoke::VoxelizeOptions{}, obstacles);
    }
}

} // namespace

int main(int argc, char** argv) {
    std::map<std::string, std::string> arg;
    for (int a = 1; a + 1 < argc; a += 2) arg[argv[a]] = argv[a + 1];
    const auto number = [&](const char* name, double fallback) {
        return arg.count(name) ? std::atof(arg[name].c_str()) : fallback;
    };
    GpuContext  context;
    std::string error;
    if (!context.create(error)) {
        std::printf("GRESKA: %s\n", error.c_str());
        return 2;
    }
    const GpuPath path = arg["--put"] == "compute"    ? GpuPath::Compute
                         : arg["--put"] == "fragment" ? GpuPath::Fragment
                                                      : bestPath();
    try {
        const int          n = std::max(4, static_cast<int>(number("--mreza", 64)));
        smoke::GridSize    grid{n, n, n};
        smoke::SmokeParams params;
        smoke::ObstacleGrid obstacles;
        const bool house = arg["--scena"] == "kuca";
        const bool building = arg["--scena"] == "zgrada";
        if (house) setUpHouse(grid, params, obstacles);
        if (building) {
            const smoke::scenes::BuildingState state;
            grid = smoke::scenes::buildingGrid(0.1f);
            smoke::scenes::buildingParams(state, grid, params);
            smoke::scenes::buildingObstacles(state, grid, obstacles);
            smoke::scenes::addBuildingDoor(state, 0.0f, obstacles);
        }

        PressureSettings relaxation;  // Jacobi and red-black SOR
        relaxation.sorSkipsSolids = arg["--sor"] != "cpu";
        PressureSettings mg;
        mg.method         = PressureMethod::Multigrid;
        mg.omega          = static_cast<float>(number("--omega", mg.omega));
        mg.preSmooth      = static_cast<int>(number("--pre", mg.preSmooth));
        mg.postSmooth     = static_cast<int>(number("--post", mg.postSmooth));
        mg.coarsestSmooth = static_cast<int>(number("--najgrublja", mg.coarsestSmooth));

        GpuSolver solver(grid, params, path);
        solver.pressure() = relaxation;
        if (house || building) solver.setObstacles(obstacles);
        const int steps = std::max(1, static_cast<int>(number("--koraci", 60)));
        for (int s = 0; s < steps; ++s) solver.step();

        std::printf("# %s | OpenGL %s | put %s | %s %dx%dx%d | poslije %d koraka | V(%d,%d) omega %.2f, najgrublja %d\n",
                    context.info().renderer.c_str(), context.info().version.c_str(), pathName(path),
                    building ? "zgrada" : house ? "kuca" : "kutija", grid.nx, grid.ny, grid.nz, steps, mg.preSmooth, mg.postSmooth,
                    static_cast<double>(mg.omega), mg.coarsestSmooth);
        const int repeats = std::max(1, static_cast<int>(number("--ponavljanja", 10)));
        double fastest = 0.0, slowest = 0.0;
        const auto measure = [&](const smoke::SmokeParams& p, const PressureSettings& s) {
            std::vector<double> ms;
            PressureMeasurement m;
            solver.measurePressure(p, s);  // warm-up
            for (int r = 0; r < repeats; ++r) {
                m = solver.measurePressure(p, s);
                ms.push_back(m.ms);
            }
            std::sort(ms.begin(), ms.end());
            const std::size_t half = ms.size() / 2;
            m.ms    = ms.size() % 2 ? ms[half] : 0.5 * (ms[half - 1] + ms[half]);
            fastest = ms.front();
            slowest = ms.back();
            return m;
        };
        smoke::SmokeParams none = params;
        none.jacobiIterations = 0;
        const double start = measure(none, relaxation).rmsResidual;
        std::printf("metoda,rad,rms_ostatak,max_ostatak,rms_prema_pocetku,ms_medijan,ms_min,ms_max\n");
        const auto row = [&](const char* name, int work, const PressureMeasurement& m) {
            std::printf("%s,%d,%.4g,%.4g,%.3g,%.3f,%.3f,%.3f\n", name, work, m.rmsResidual, m.maxResidual,
                        start > 0.0 ? m.rmsResidual / start : 0.0, m.ms, fastest, slowest);
        };
        for (const int k : {10, 20, 40, 80, 160, 320}) {
            smoke::SmokeParams p = params;
            p.jacobiIterations   = k;
            row("jacobi", k, measure(p, relaxation));
        }
        for (const float omega : {1.5f, 1.8f})
            for (const int k : {3, 6, 12, 24, 48, 96}) {
                smoke::SmokeParams p = params;
                p.pressureSolver     = smoke::PressureSolver::RedBlackGaussSeidel;
                p.sorOmega           = omega;
                p.jacobiIterations   = k;
                row(omega == 1.5f ? "sor_1.5" : "sor_1.8", k, measure(p, relaxation));
            }
        for (const int c : {1, 2, 3, 4, 6, 8, 12}) {
            PressureSettings s = mg;
            s.cycles           = c;
            row("multigrid", c, measure(params, s));
        }
        return 0;
    } catch (const std::exception& e) {
        std::printf("GRESKA: %s\n", e.what());
        return 1;
    }
}
