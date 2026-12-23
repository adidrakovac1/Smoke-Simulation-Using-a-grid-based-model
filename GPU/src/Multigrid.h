#pragma once

#include "FieldTexture.h"
#include "GridKernel.h"
#include "smoke/GridSize.h"
#include "smokegpu/GpuPath.h"
#include "smokegpu/PressureSettings.h"

#include <functional>
#include <memory>
#include <vector>

namespace smoke::gpu {

/// Geometric multigrid for the pressure equation (decision D30; Glimberg et al. 2009, Goodnight et al. 2003).
///
/// Relaxation (Jacobi, red-black) removes quickly the errors that change from cell to cell, but very slowly those
/// that stretch over the whole box. On a grid with twice as large cells a long error is half as long. So one
/// V-cycle relaxes a little, moves what is left (the residual) to the next coarser grid, solves there in the same
/// way, and adds the correction back.
///
/// The finest level keeps the equation and the obstacle rule of the other solvers (pressure.glsl,
/// extend_into_solids.glsl), so all of them approach the same solution. This class owns only the coarse levels.
class Multigrid {
public:
    /// Throws std::runtime_error when a shader does not compile.
    explicit Multigrid(GpuPath path);

    /// Coarse levels for this grid and these obstacles (cells: the Byte texture of GpuSolver). Call again when either
    /// changes. Coarsening goes on until no axis has more than 4 cells.
    void build(const GridSize& grid, const FieldTexture& cells);

    /// One V-cycle on pressure. extendFine() must refresh the solid cells of pressure (extend_into_solids.glsl).
    void cycle(FieldTexture& pressure, FieldTexture& scratch, const FieldTexture& divergence, const FieldTexture& cells,
               const PressureSettings& settings, const std::function<void()>& extendFine);

    /// r = divergence - laplacian(p) on the finest level (for measurements); valid until the next call.
    const FieldTexture& residual(const FieldTexture& pressure, const FieldTexture& divergence, const FieldTexture& cells);

    int levelCount() const { return static_cast<int>(levels_.size()); }  // the finest one included

private:
    struct Level {
        GridSize     size;
        FieldTexture faces, residual;
        FieldTexture error, errorScratch, rhs;  // coarse levels only
    };

    void smoothFine(FieldTexture& p, FieldTexture& scratch, const FieldTexture& divergence, const FieldTexture& cells,
                    int iterations, float omega, const std::function<void()>& extendFine);
    void smooth(Level& level, int iterations, float omega);
    void descend(std::size_t index, const PressureSettings& settings);
    void correct(FieldTexture& p, FieldTexture& scratch, const Level& coarse);
    void restrictInto(Level& coarse, const Level& fine);

    GpuPath    path_;
    GridKernel faces_, coarsenFaces_, smoothFine_, smooth_, residualFine_, residual_, restrict_, balance_, correct_;
    std::vector<std::unique_ptr<Level>> levels_;
};

} // namespace smoke::gpu
