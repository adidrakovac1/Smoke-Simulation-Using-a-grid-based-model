// D25: smoke left in the box fades to nothing, and a fan still moves smoke after its source has stopped
// (docs/plan/OBSTACLES.md, section 12).
#include "doctest/doctest.h"
#include "smoke/SmokeSolver.h"

#include <cstring>

using namespace smoke;

namespace {

struct Total {
    double    mass = 0.0, momentX = 0.0;
    long long nonZero = 0;
    double    centreX() const { return momentX / mass; }
};

Total total(const SmokeSolver& s) {
    const DensityView v = s.density();
    Total             t;
    for (int k = 0; k < v.nz; ++k)
        for (int j = 0; j < v.ny; ++j)
            for (int i = 0; i < v.nx; ++i) {
                const double d = v.origin[i + v.strideJ * j + v.strideK * k];
                t.mass += d;
                t.momentX += d * i;
                t.nonZero += d != 0.0;
            }
    return t;
}

} // namespace

TEST_CASE("D25 fade multiplies by 1 / (1 + dt * rate) and the floor makes it exactly zero") {
    SolverConfig config;
    config.grid                 = {16, 16, 16};
    config.params.source        = {0.5f, 0.5f, 0.5f, 1.0f, 60.0f, 0.0f};  // smoke everywhere, no motion
    config.params.buoyancyAlpha = 0.0f;
    config.params.fadeRate      = 5.0f;
    config.params.fadeFloor     = 0.01f;
    SmokeSolver solver(config);
    solver.step();
    const double expected = 1.0 / (1.0 + config.params.dt * 5.0);
    CHECK(total(solver).mass / (16.0 * 16.0 * 16.0) == doctest::Approx(expected));
    solver.params().source.radius = 0.0f;
    for (int n = 0; n < 200; ++n) solver.step();
    CHECK(total(solver).nonZero == 0);
}

TEST_CASE("D25 a fan moves the smoke that is left after the source has stopped") {
    SolverConfig config;
    config.grid                 = {32, 24, 24};
    config.params.source        = {0.3f, 0.5f, 0.5f, 0.12f, 20.0f, 0.0f};
    config.params.buoyancyAlpha = 0.0f;
    config.params.fans[0]       = {0.05f, 0.5f, 0.5f, 1.0f, 0.0f, 0.0f, 0.2f, 0.9f, 20.0f, 8.0f};
    SmokeSolver still(config), blown(config);
    for (SmokeSolver* s : {&still, &blown}) {
        for (int n = 0; n < 20; ++n) s->step();
        s->params().source.radius = 0.0f;  // the source stops
    }
    REQUIRE(total(still).mass > 0.0);
    blown.params().fanCount = 1;  // the fan starts only now
    for (int n = 0; n < 60; ++n) {
        still.step();
        blown.step();
    }
    MESSAGE("centre of the smoke along x, without / with the fan: " << total(still).centreX() << " / "
                                                                     << total(blown).centreX());
    CHECK(total(blown).centreX() > total(still).centreX() + 1.0);
}

TEST_CASE("D25 fade: same bits for every thread count") {
    SolverConfig base;
    base.grid                    = {24, 18, 20};
    base.params.jacobiIterations = 8;
    base.params.fadeRate         = 0.5f;
    base.params.fadeFloor        = 0.001f;
    ObstacleGrid obstacles(base.grid);
    for (int k = 8; k <= 10; ++k)
        for (int j = 6; j <= 9; ++j)
            for (int i = 10; i <= 13; ++i) obstacles.set(i, j, k, CellType::Solid);
    for (bool withObstacles : {false, true}) {
        SmokeSolver serial(base);
        if (withObstacles) REQUIRE(serial.setObstacles(obstacles));
        for (int n = 0; n < 20; ++n) serial.step();
        CHECK(total(serial).mass > 0.0);
        for (int threads : {2, 3, 6}) {
            SolverConfig config = base;
            config.backend      = Backend::CpuParallel;
            config.threads      = threads;
            SmokeSolver parallel(config);
            if (withObstacles) REQUIRE(parallel.setObstacles(obstacles));
            for (int n = 0; n < 20; ++n) parallel.step();
            const DensityView a = serial.density(), b = parallel.density();
            long long         different = 0;
            for (int k = 0; k < a.nz; ++k)
                for (int j = 0; j < a.ny; ++j)
                    for (int i = 0; i < a.nx; ++i) {
                        const std::ptrdiff_t at = i + a.strideJ * j + a.strideK * k;
                        different += std::memcmp(a.origin + at, b.origin + at, sizeof(float)) != 0;
                    }
            CHECK(different == 0);
        }
    }
}
