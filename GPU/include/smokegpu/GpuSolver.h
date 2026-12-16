#pragma once

// Public headers of the CPU solver, read only (D28): the GPU version uses the same grid size, parameters,
// density description and stage timings, so both versions simulate the same thing and report the same way.
#include "smoke/DensityView.h"
#include "smoke/GridSize.h"
#include "smoke/SmokeParams.h"
#include "smoke/StepTimings.h"

#include <array>
#include <vector>

namespace smoke::gpu {

/// GPU implementation of the smoke simulation (OpenGL 4.3 compute shaders, D28).
///
/// Same public methods as smoke::SmokeSolver (Solver/include/smoke/SmokeSolver.h), so the later
/// visualization of the GPU version (G4 in GPU/README.md) can use it in the same way. The class has its own
/// name on purpose: the comparison and benchmark programs link the CPU solver as a reference next to it.
///
/// STATUS (G1): the fields live on the GPU and reset/resize/density() work; the stages of step() are not
/// written yet (G2). Until then step() changes nothing but stepCount().
///
/// Needs a current OpenGL 4.3+ context on the calling thread (GpuContext or the Renderer's window).
class GpuSolver {
public:
    explicit GpuSolver(const GridSize& grid = {}, const SmokeParams& params = {});
    ~GpuSolver();
    GpuSolver(const GpuSolver&)            = delete;
    GpuSolver& operator=(const GpuSolver&) = delete;

    /// Advance the simulation by dt seconds (one step). G2: the stages are not written yet.
    void step(float dt);
    void step() { step(params_.dt); }

    /// Clear all fields (grid size stays).
    void reset();
    /// Reallocate everything for a new grid size and reset. Not cheap: do not call every frame.
    void resize(const GridSize& newSize);

    const GridSize&    gridSize() const { return grid_; }
    SmokeParams&       params() { return params_; }
    const SmokeParams& params() const { return params_; }
    long long          stepCount() const { return steps_; }

    /// Copies the density from the GPU to host memory and describes it (same meaning as in the CPU solver).
    /// This copy costs time and is measured separately from the step (GPU/README.md, mjerenje).
    DensityView density() const;

    const StepTimings& lastTimings() const { return timings_; }

private:
    // Same fields as the CPU state (Solver/src/SmokeState.h, ARCHITECTURE.md 3.3): one buffer per field,
    // "0" = the second copy for double buffering.
    enum Field : int {
        Density, Density0,
        Temperature, Temperature0,
        U, U0, V, V0, W, W0,
        Pressure, Pressure0,
        Divergence,
        VorticityX, VorticityY, VorticityZ, VorticityMagnitude,
        FieldCount
    };

    void allocate();
    void release();
    long long paddedCells() const;  // (nx+2)(ny+2)(nz+2): interior + ghost layer, as on the CPU

    GridSize    grid_;
    SmokeParams params_;
    StepTimings timings_;
    long long   steps_ = 0;

    std::array<unsigned, FieldCount> buffers_{};  // OpenGL shader storage buffers
    mutable std::vector<float>       hostDensity_;  // target of the density() copy
};

} // namespace smoke::gpu
