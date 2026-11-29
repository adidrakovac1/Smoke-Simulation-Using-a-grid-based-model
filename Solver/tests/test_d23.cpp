// D23: soft source rim, cone-shaped fan that walls block, moving obstacles and outflow cells
// (docs/plan/MATH.md, section 3; docs/plan/OBSTACLES.md, section 10).
#include "doctest/doctest.h"
#include "smoke/SmokeSolver.h"
#include "stages/ObstacleLists.h"
#include "stages/Stages.h"
#include "test_helpers.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <memory>
#include <vector>

using namespace smoke;
using namespace smoke::serial;

namespace {

void addBlock(ObstacleGrid& grid, int i0, int i1, int j0, int j1, int k0, int k1, bool moving) {
    for (int k = k0; k <= k1; ++k)
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i) {
                grid.set(i, j, k, CellType::Solid);
                if (moving) grid.setMoving(i, j, k);
            }
}

float densityAt(const SmokeSolver& s, int i, int j, int k) {
    const DensityView v = s.density();
    return v.origin[(i - 1) + v.strideJ * (j - 1) + v.strideK * (k - 1)];
}

double mass(const SmokeSolver& s) {
    const GridSize g = s.gridSize();
    double         m = 0.0;
    for (int k = 1; k <= g.nz; ++k)
        for (int j = 1; j <= g.ny; ++j)
            for (int i = 1; i <= g.nx; ++i) m += densityAt(s, i, j, k);
    return m;
}

long long differentCells(const SmokeSolver& a, const SmokeSolver& b) {
    const GridSize g = a.gridSize();
    long long      n = 0;
    for (int k = 1; k <= g.nz; ++k)
        for (int j = 1; j <= g.ny; ++j)
            for (int i = 1; i <= g.nx; ++i) {
                const float x = densityAt(a, i, j, k), y = densityAt(b, i, j, k);
                n += std::memcmp(&x, &y, sizeof(float)) != 0;
            }
    return n;
}

} // namespace

TEST_CASE("D23 soft source: full in the middle, fades towards the rim, nothing outside") {
    const GridSize g{17, 17, 17};
    SmokeState     s;
    s.resize(g);
    SmokeParams p;
    p.source = {0.5f, 0.5f, 0.5f, 6.0f / 17.0f, 2.0f, 2.0f, 0.5f};  // centre cell 9, radius 6, rim from 3 to 6
    addSources(s, p, 1.0f, wholeInterior(g));
    CHECK(s.density.at(9, 9, 9) == 2.0f);
    CHECK(s.density.at(11, 9, 9) == 2.0f);
    CHECK(s.density.at(13, 9, 9) < 2.0f);
    CHECK(s.density.at(14, 9, 9) < s.density.at(13, 9, 9));
    CHECK(s.density.at(14, 9, 9) > 0.0f);
    CHECK(s.density.at(16, 9, 9) == 0.0f);
}

TEST_CASE("D23 fan cone is wider and slower further away; a wall stops the push") {
    const GridSize g{32, 24, 24};
    SmokeParams    p;
    p.fanCount = 1;
    p.fans[0]  = {0.1f, 0.5f, 0.5f, 1.0f, 0.0f, 0.0f, 2.0f / 32.0f, 0.8f, 4.0f, 1.0f};
    SmokeState cylinder, cone, walled;
    for (SmokeState* s : {&cylinder, &cone, &walled}) s->resize(g);
    applyFansSlab(cylinder, p, 0.5f, wholeInterior(g));
    p.fans[0].spread = 0.2f;
    applyFansSlab(cone, p, 0.5f, wholeInterior(g));
    CHECK(cylinder.u.at(20, 16, 12) == 0.0f);  // 3.5 cells off the axis: outside the cylinder ...
    CHECK(cone.u.at(20, 16, 12) > 0.0f);       // ... inside the cone
    CHECK(cone.u.at(20, 12, 12) < cylinder.u.at(20, 12, 12));

    ObstacleGrid grid(g);
    addBlock(grid, 14, 15, 1, 24, 1, 24, false);
    const ObstacleLists lists = buildObstacleLists(grid, walled.u);
    p.fans[0].blockedBySolids = true;
    applyFansSlab(walled, p, 0.5f, wholeInterior(g), &lists);
    CHECK(walled.u.at(10, 12, 12) == cone.u.at(10, 12, 12));
    long long behind = 0;
    for (int k = 1; k <= g.nz; ++k)
        for (int j = 1; j <= g.ny; ++j)
            for (int i = 16; i <= g.nx; ++i) behind += walled.u.at(i, j, k) != 0.0f;
    CHECK(behind == 0);
}

TEST_CASE("D23 moving obstacle: the air at its surface has the body's normal velocity") {
    const GridSize g{16, 16, 16};
    SmokeState     s;
    s.resize(g);
    s.u.at(11, 8, 8) = 1.0f;
    ObstacleGrid grid(g);
    addBlock(grid, 7, 10, 6, 10, 6, 10, true);
    grid.bodyVelocity[0]      = 3.0f;
    const ObstacleLists lists = buildObstacleLists(grid, s.u);
    enforceSolidVelocity(s, lists);
    CHECK(0.5f * (s.u.at(10, 8, 8) + s.u.at(11, 8, 8)) == 3.0f);  // front face
    CHECK(0.5f * (s.u.at(7, 8, 8) + s.u.at(6, 8, 8)) == 3.0f);    // back face
    CHECK(s.u.at(8, 8, 8) == 3.0f);                               // inside
}

TEST_CASE("D23 a moving body pushes the air in front, pulls it behind and aside; standing still it does not") {
    const GridSize g{32, 24, 24};
    for (int moving = 0; moving < 2; ++moving) {
        SmokeState s;
        s.resize(g);
        SmokeParams  p;
        ObstacleGrid grid(g);
        addBlock(grid, 12, 16, 9, 15, 9, 15, true);
        grid.bodyVelocity[0]      = moving ? 10.0f : 0.0f;
        const ObstacleLists lists = buildObstacleLists(grid, s.u);
        for (int step = 0; step < 5; ++step) {
            enforceSolidVelocity(s, lists);
            project(s, p, wholeInterior(g), nullptr, &lists);
        }
        double energy = 0.0;
        for (int k = 1; k <= g.nz; ++k)
            for (int j = 1; j <= g.ny; ++j)
                for (int i = 1; i <= g.nx; ++i)
                    if (!lists.isSolid[s.u.index(i, j, k)]) energy += s.u.at(i, j, k) * s.u.at(i, j, k);
        MESSAGE("moving " << moving << ": front " << s.u.at(17, 12, 12) << ", behind " << s.u.at(11, 12, 12)
                          << ", aside " << s.v.at(17, 17, 12) << " (body speed " << grid.bodyVelocity[0] << ")");
        if (moving) {
            CHECK(s.u.at(17, 12, 12) > 0.5f);
            CHECK(s.u.at(11, 12, 12) > 0.5f);
            CHECK(s.v.at(17, 17, 12) > 0.0f);
        } else {
            CHECK(energy == 0.0);
        }
    }
}

TEST_CASE("D23 cells the body leaves are filled with the smoke next to them") {
    SolverConfig config;
    config.grid                 = {20, 16, 16};
    config.params.source        = {0.5f, 0.5f, 0.5f, 1.0f, 60.0f, 0.0f};  // smoke everywhere
    config.params.buoyancyAlpha = 0.0f;
    SmokeSolver  solver(config);
    ObstacleGrid a(config.grid), b(config.grid);
    addBlock(a, 8, 11, 1, 6, 6, 10, true);  // stands on the floor
    addBlock(b, 9, 12, 1, 6, 6, 10, true);
    REQUIRE(solver.setObstacles(a));
    solver.step();
    REQUIRE(solver.setObstacles(b));
    CHECK(densityAt(solver, 8, 3, 8) > 0.5f);    // uncovered
    CHECK(densityAt(solver, 8, 1, 8) > 0.5f);    // uncovered, next to the floor
    CHECK(densityAt(solver, 12, 3, 8) == 0.0f);  // newly covered
}

TEST_CASE("D23 outflow cells fade smoke by exactly 1 / (1 + dt * rate) per step, only there") {
    SolverConfig config;
    config.grid                 = {16, 16, 16};
    config.params.source        = {0.5f, 0.5f, 0.5f, 1.0f, 60.0f, 0.0f};  // smoke everywhere, no motion
    config.params.buoyancyAlpha = 0.0f;
    SmokeSolver  solver(config);
    ObstacleGrid grid(config.grid);
    for (int k = 1; k <= 16; ++k)
        for (int j = 1; j <= 16; ++j)
            for (int i = 10; i <= 16; ++i) grid.set(i, j, k, CellType::Outflow);
    grid.outflowRate = 5.0f;
    REQUIRE(solver.setObstacles(grid));
    solver.step();
    CHECK(densityAt(solver, 5, 8, 8) == doctest::Approx(1.0));
    CHECK(densityAt(solver, 12, 8, 8) == doctest::Approx(1.0 / (1.0 + config.params.dt * 5.0)));
}

// The same check as `smoke_bench --verify`, so it also runs where only the test program can be started.
// The limit is the one of --verify; on the machine that made the file the result is expected to be bit-identical.
TEST_CASE("the default solver still gives the PC-2 reference (64^3, 100 steps)") {
    std::ifstream file(SMOKE_REFERENCE_FILE, std::ios::binary);
    if (!file) {
        MESSAGE("reference file not found, nothing checked");
        return;
    }
    std::vector<float> reference(64 * 64 * 64);
    file.read(reinterpret_cast<char*>(reference.data()), static_cast<std::streamsize>(reference.size() * sizeof(float)));
    REQUIRE(file.gcount() == static_cast<std::streamsize>(reference.size() * sizeof(float)));
    SolverConfig config;
    config.grid = {64, 64, 64};
    SmokeSolver solver(config);
    for (int step = 0; step < 100; ++step) solver.step();
    long long   different = 0;
    double      maxDiff = 0.0, maxRef = 0.0;
    std::size_t n = 0;
    for (int k = 1; k <= 64; ++k)
        for (int j = 1; j <= 64; ++j)
            for (int i = 1; i <= 64; ++i, ++n) {
                const double diff = std::fabs(static_cast<double>(densityAt(solver, i, j, k)) - reference[n]);
                different += densityAt(solver, i, j, k) != reference[n];
                maxDiff = std::max(maxDiff, diff);
                maxRef  = std::max(maxRef, std::fabs(static_cast<double>(reference[n])));
            }
    MESSAGE("PC-2 reference: cells that differ " << different << ", relative error " << maxDiff / maxRef);
    CHECK(maxDiff / maxRef <= 1.0e-4);
}

TEST_CASE("D23 everything together: same bits for every thread count, finite values") {
    SolverConfig base;
    base.grid                    = {32, 18, 24};
    base.params.jacobiIterations = 8;
    base.params.source           = {0.3f, 0.3f, 0.5f, 0.15f, 10.0f, 10.0f, 0.6f};
    base.params.fanCount         = 1;
    base.params.fans[0] = {0.1f, 0.4f, 0.5f, 1.0f, 0.1f, 0.2f, 0.08f, 0.7f, 30.0f, 8.0f, 0.25f, true};
    SmokeSolver                               serial(base);
    std::vector<std::unique_ptr<SmokeSolver>> parallel;
    for (int threads : {2, 3, 6}) {
        SolverConfig c = base;
        c.backend      = Backend::CpuParallel;
        c.threads      = threads;
        parallel.push_back(std::make_unique<SmokeSolver>(c));
    }
    for (int step = 0; step < 40; ++step) {
        ObstacleGrid grid(base.grid);
        for (int k = 1; k <= 24; ++k)
            for (int j = 1; j <= 18; ++j)
                for (int i = 29; i <= 32; ++i) grid.set(i, j, k, CellType::Outflow);
        grid.outflowRate = 4.0f;
        addBlock(grid, 22, 24, 10, 18, 1, 24, false);
        const int x = 4 + step / 4;
        addBlock(grid, x, x + 3, 1, 8, 9, 14, true);
        grid.bodyVelocity[0] = 0.25f / base.params.dt;
        REQUIRE(serial.setObstacles(grid));
        serial.step();
        for (auto& p : parallel) {
            REQUIRE(p->setObstacles(grid));
            p->step();
        }
    }
    CHECK(std::isfinite(mass(serial)));
    for (auto& p : parallel) CHECK(differentCells(serial, *p) == 0);
}
