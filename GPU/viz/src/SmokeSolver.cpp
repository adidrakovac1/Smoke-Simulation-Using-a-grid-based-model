#include "smoke/SmokeSolver.h"

#include "smokegpu/GpuSolver.h"

#include <spdlog/spdlog.h>

namespace smoke {

unsigned GpuDensity::texture() const { return solver_->densityTexture(); }
GridSize GpuDensity::size() const { return solver_->gridSize(); }
GpuDensity::operator DensityView() const { return solver_->density(); }

SmokeSolver::SmokeSolver(const SolverConfig& config)
    : gpu_(std::make_unique<gpu::GpuSolver>(config.grid, config.params)) {
    // The scene's own message still says CpuParallel (Integration/ is not changed), so say what really runs.
    spdlog::info("[smoke_gpu_viz] this solver runs on the GPU, {} shaders", gpu::pathName(gpu_->path()));
}
SmokeSolver::~SmokeSolver() = default;

gpu::PressureSettings& gpuPressureSettings() {
    static gpu::PressureSettings settings = [] {
        gpu::PressureSettings s;
        s.method = gpu::PressureMethod::Multigrid;
        return s;
    }();
    return settings;
}

void SmokeSolver::step(float dt) {
    gpu_->pressure() = gpuPressureSettings();
    gpu_->step(dt);
}
void SmokeSolver::step() { step(params().dt); }
void SmokeSolver::reset() { gpu_->reset(); }
void SmokeSolver::resize(const GridSize& newSize) { gpu_->resize(newSize); }

const GridSize&    SmokeSolver::gridSize() const { return gpu_->gridSize(); }
SmokeParams&       SmokeSolver::params() { return gpu_->params(); }
const SmokeParams& SmokeSolver::params() const { return static_cast<const gpu::GpuSolver&>(*gpu_).params(); }
long long          SmokeSolver::stepCount() const { return gpu_->stepCount(); }

bool SmokeSolver::setObstacles(const ObstacleGrid& grid) { return gpu_->setObstacles(grid); }
void SmokeSolver::clearObstacles() { gpu_->clearObstacles(); }
bool SmokeSolver::hasObstacles() const { return gpu_->hasObstacles(); }

GpuDensity         SmokeSolver::density() const { return GpuDensity(*gpu_); }
Diagnostics        SmokeSolver::diagnostics() const { return gpu_->diagnostics(); }
const StepTimings& SmokeSolver::lastTimings() const { return gpu_->lastTimings(); }

} // namespace smoke
