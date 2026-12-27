#pragma once

// Public headers of the CPU solver, read only (D28): the GPU version uses the same grid size, parameters,
// obstacles, density description and stage timings, so both versions simulate the same thing.
#include "smoke/DensityView.h"
#include "smoke/Diagnostics.h"
#include "smoke/GridSize.h"
#include "smoke/Obstacles.h"
#include "smoke/SmokeParams.h"
#include "smoke/StepTimings.h"
#include "smokegpu/DuctAir.h"
#include "smokegpu/GpuPath.h"
#include "smokegpu/FanJet.h"
#include "smokegpu/Gap.h"
#include "smokegpu/PressureSettings.h"
#include "smokegpu/SourceColours.h"
#include "smokegpu/StageTiming.h"

#include <array>
#include <memory>
#include <vector>

namespace smoke::gpu {

/// The place where a source makes smoke and heat.
enum class SourceShape {
    Sphere,  ///< as on the CPU (default). The ball itself can be seen at the start of the smoke.
    Fire     ///< D32: low and ragged, changing with the simulated time; about the same amount of smoke per second
};

/// GPU implementation of the smoke simulation (OpenGL: compute or fragment shaders, D28 and D29).
///
/// Every stage of the step runs on the GPU, in the order of MATH.md section 2 and of the CPU step
/// (Solver/src/SmokeSolver.cpp, runStep), with the same parameters: several sources, fans, vorticity confinement,
/// Jacobi or red-black SOR, warm start, obstacles (also moving), fading. The result is close to the CPU result but
/// not bit-identical (smoke_gpu_compare measures the difference).
///
/// Same public methods as smoke::SmokeSolver. The class has its own name on purpose: the comparison program
/// links the CPU solver as a reference next to it.
///
/// Needs a current OpenGL 4.1+ context on the calling thread (GpuContext or the Renderer's window), also when it
/// is destroyed. Every method restores the OpenGL state it changes (src/GlStateGuard.h).
class GpuSolver {
public:
    /// Uses the best path of the current context.
    explicit GpuSolver(const GridSize& grid = {}, const SmokeParams& params = {});
    /// Uses this path; throws std::runtime_error if the context cannot run it.
    GpuSolver(const GridSize& grid, const SmokeParams& params, GpuPath path);
    ~GpuSolver();
    GpuSolver(const GpuSolver&)            = delete;
    GpuSolver& operator=(const GpuSolver&) = delete;

    /// Advance the simulation by dt seconds (one step). Only sends the work to the GPU: it returns before the
    /// GPU has finished (measure with lastTimings() or finish()).
    void step(float dt);
    void step() { step(params().dt); }
    /// Waits until the GPU has done everything (for measurements).
    void finish() const;

    /// Clear all fields (grid size and obstacles stay).
    void reset();
    /// Reallocate everything for a new grid size and reset; removes the obstacles. Not cheap.
    void resize(const GridSize& newSize);

    GpuPath            path() const;
    const GridSize&    gridSize() const;
    SmokeParams&       params();
    const SmokeParams& params() const;
    long long          stepCount() const;

    /// Which pressure solver the GPU uses (D30). May be changed between any two steps.
    PressureSettings&       pressure();
    const PressureSettings& pressure() const;
    /// Own colour for the smoke of every source (D32). May be changed between any two steps; the colours hold for the smoke
    /// that enters from then on.
    SourceColours&       sourceColours();
    const SourceColours& sourceColours() const;
    SourceShape& sourceShape();
    Gap& gap();  ///< used only where setObstacles found gap cells
    FanJet& fanJet();
    /// Friction, cooling and fans of ventilation ducts, at most kMaxDucts (more are ignored). Empty (default) = none. May be changed between any two steps.
    std::vector<DuctAir>& ducts();
    /// Solves the pressure equation of the last step once more, from p = 0, with these parameters, and measures the
    /// time and the remaining error. The state of the simulation does not change. For smoke_gpu_pressure.
    PressureMeasurement measurePressure(const SmokeParams& params, const PressureSettings& settings);

    /// Same meaning as in SmokeSolver. The cell types are prepared on the CPU and copied to the GPU here, once
    /// per change; the step itself then handles the obstacles on the GPU.
    bool setObstacles(const ObstacleGrid& grid);
    void clearObstacles();
    /// setObstacles works only on the box around the cells that changed. false = on the whole grid, the version before
    /// D38: the same result, slower, only to compare the two.
    void setObstaclesByRegion(bool on);
    /// The gradient (D40), the vorticity confinement (D41) and the advection of velocity (D42) in one pass with the velocity of the solid cells.
    /// false = in separate passes, only to compare the two.
    void setFusedPasses(bool on);
    /// No air goes through the corners of obstacles (D44, shaders/solid_rule.glsl). false (default) = the rule of the CPU, which
    /// smoke_gpu_compare needs. Changes the result.
    void setCornersByAxis(bool on);
    bool hasObstacles() const;

    /// The density as an OpenGL 3D texture (GL_R32F, interior cells only, linear filtering), for drawing without
    /// any copy to the CPU. Valid until the next resize().
    unsigned densityTexture() const;
    /// The same for the colour (GL_RGBA16F): rgb = colour * amount, a = amount, the part of the density that has a colour
    /// of its own. 0 when sourceColours() was off in the last step. Valid until the next step() or resize().
    unsigned colourTexture() const;
    /// Copies the density to host memory (waits for the GPU). Only for numbers and tests, not for drawing.
    DensityView density() const;
    /// Copies the velocity to host memory, for tests (slow): x, y, z and one unused number per cell, in cells/s, with the
    /// ghost layer: cell (i, j, k) is number i + (nx + 2) * (j + (ny + 2) * k).
    void downloadVelocity(std::vector<float>& out) const;
    /// The same for the pressure of the last step, one number per cell. In Pa it is  p * kAirDensity * h^2 / dt  (h = cell size in m).
    void downloadPressure(std::vector<float>& out) const;
    void downloadTemperature(std::vector<float>& out) const;  ///< the same, one number per cell
    /// Temperature of these cells (with the ghost layer: 1 = the first inside), read every 10 steps without waiting for the GPU,
    /// so some steps old. Empty until the first values arrive, and again after reset().
    void setProbes(const std::vector<std::array<int, 3>>& cells);
    const std::vector<float>& probeTemperatures() const;
    /// The flow of each of ducts() where its fan reads it, m^3/s, + = along +x; read in the same way.
    const std::vector<float>& ductFlows() const;
    /// Copies all fields to host memory and computes the same numbers as the CPU solver. Slow, on demand.
    Diagnostics diagnostics() const;

    /// GPU time of the stages, from the newest step whose measurement has arrived (a few steps old).
    const StepTimings& lastTimings() const;
    /// May be changed between any two steps. With Wait, lastTimings() is the last step itself.
    void setStageTiming(StageTiming mode);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace smoke::gpu
