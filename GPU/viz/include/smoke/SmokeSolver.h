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
#include "smokegpu/DuctAir.h"
#include "smokegpu/FanJet.h"
#include "smokegpu/Gap.h"
#include "smokegpu/PressureSettings.h"
#include "smokegpu/SourceColours.h"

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
    unsigned colourTexture() const;  // 0 = one colour for all smoke
    GridSize size() const;
    operator DensityView() const;

private:
    const gpu::GpuSolver* solver_;
};

/// How the smoke is drawn (D34). Neither changes the simulation; off = as in the CPU version.
struct SmokeDrawing {
    bool halfSize   = true;  ///< the smoke at half the width and height, the scene stays sharp
    float clipTop   = 1.0e9f;  ///< smoke above this height is not drawn (views from above)
    int  lightCells = 1;     ///< light once per cell (1), per 2 x 2 x 2 cells (2), or for every sample of a ray (0)
};

/// Settings that only the GPU version has, chosen in their own panels (viz/src/main.cpp): the scenes keep their solver
/// private and know nothing about multigrid (D30) or colours per source (D32). step() reads them.
struct GpuSceneSettings {
    gpu::PressureSettings pressure;
    gpu::SourceColours    colours;
    SmokeDrawing          drawing;
    bool                  frozen = false;  ///< step() does nothing: for measuring the drawing on the same smoke
    gpu::Gap              gap;
    gpu::FanJet           fanJet;
    bool                  cornersByAxis = false;  ///< GpuSolver::setCornersByAxis
    std::vector<gpu::DuctAir> ducts;  ///< GpuSolver::ducts
    std::vector<std::array<int, 3>> probes;       ///< GpuSolver::setProbes
    std::vector<float>              probeValues;  ///< written by step(): GpuSolver::probeTemperatures
    std::vector<float>              ductFlows;    ///< written by step(): GpuSolver::ductFlows
    bool                  sourcesAsSpheres = false;  ///< off: gpu::SourceShape::Fire
    int                   sourceCount = 1;  ///< written by step(): how many sources the scene has
};
GpuSceneSettings& gpuSceneSettings();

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
