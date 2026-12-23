#pragma once

// GPU stand-in for Solver/include/smoke/SmokeSolver.h (G4). Only smoke_gpu_viz sees this file: the scenes from
// Integration/ are compiled against it unchanged, and their smoke is then computed by smoke::gpu::GpuSolver.

#include "smoke/DensityView.h"
#include "smoke/Diagnostics.h"
#include "smoke/GridSize.h"
#include "smoke/Obstacles.h"
#include "smoke/SmokeParams.h"
#include "smoke/SolverConfig.h"
#include "smoke/StepTimings.h"
#include "smokegpu/PressureSettings.h"

#include <memory>

namespace smoke {

namespace gpu {
class GpuSolver;
}

/// What density() returns here. Drawing (smokeviz::Texture3D) takes the texture, so the density never leaves the
/// GPU. Code that wants numbers converts it to a DensityView; only that copies the density to the CPU.
class GpuDensity {
public:
    explicit GpuDensity(const gpu::GpuSolver& solver) : solver_(&solver) {}
    unsigned texture() const;
    GridSize size() const;
    operator DensityView() const;

private:
    const gpu::GpuSolver* solver_;
};

/// The pressure solver of every smoke box in smoke_gpu_viz, chosen in its own panel (viz/src/main.cpp): the scenes
/// keep their solver private and know nothing about multigrid. Default: multigrid (D30).
gpu::PressureSettings& gpuPressureSettings();

class SmokeSolver {
public:
    /// backend, threads and the other CPU settings of the config are ignored.
    explicit SmokeSolver(const SolverConfig& config = {});
    ~SmokeSolver();
    SmokeSolver(const SmokeSolver&)            = delete;
    SmokeSolver& operator=(const SmokeSolver&) = delete;

    void step(float dt);
    void step();
    void reset();
    void resize(const GridSize& newSize);

    const GridSize&    gridSize() const;
    SmokeParams&       params();
    const SmokeParams& params() const;
    long long          stepCount() const;
    int                threadCount() const { return 0; }  // no CPU threads

    bool setObstacles(const ObstacleGrid& grid);
    void clearObstacles();
    bool hasObstacles() const;

    GpuDensity         density() const;
    Diagnostics        diagnostics() const;
    const StepTimings& lastTimings() const;  // GPU time

private:
    std::unique_ptr<gpu::GpuSolver> gpu_;
};

} // namespace smoke
