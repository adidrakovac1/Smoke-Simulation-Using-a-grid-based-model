#pragma once

#include "FieldTexture.h"
#include "GridKernel.h"
#include "smoke/GridSize.h"
#include "smokegpu/GpuPath.h"
#include "smokegpu/PressureSettings.h"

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
/// Obstacles: every level, the finest one too, uses the open shares of the cell faces (mg_operator.glsl). The other
/// solvers instead put the mean of the open neighbours into a solid cell (extend_into_solids.glsl). At a wall at least
/// two cells thick that is the same except at its edges; through an obstacle one cell thick it lets pressure leak. The
/// coarse levels do not have that leak, and with a finest level that had it the cycles diverged (building scene, D31).
class Multigrid {
public:
    /// Throws std::runtime_error when a shader does not compile.
    explicit Multigrid(GpuPath path);

    /// Coarse levels for this grid and these obstacles (cells: the Byte texture of GpuSolver). Call again when either
    /// changes. Coarsening goes on until no axis has more than 4 cells.
    void build(const GridSize& grid, const FieldTexture& cells);

    /// One V-cycle on pressure. Solid cells of pressure are not touched: extend into them after the last cycle.
    void cycle(FieldTexture& pressure, FieldTexture& scratch, const FieldTexture& divergence,
               const PressureSettings& settings);

    /// For measurements, valid until the next call. ownEquation: the remaining error of the equation of this class;
    /// otherwise of the one that Jacobi and red-black SOR solve.
    const FieldTexture& residual(const FieldTexture& pressure, const FieldTexture& divergence, const FieldTexture& cells,
                                 bool ownEquation);

    int levelCount() const { return static_cast<int>(levels_.size()); }  // the finest one included

private:
    struct Level {
        GridSize     size;
        FieldTexture faces, residual;
        FieldTexture error, errorScratch, rhs;  // coarse levels only
    };

    void smooth(FieldTexture& p, FieldTexture& scratch, const FieldTexture& rhs, const FieldTexture& faces, int iterations,
                float omega);
    void computeResidual(Level& level, const FieldTexture& p, const FieldTexture& rhs);
    void descend(std::size_t index, const PressureSettings& settings);
    void correct(FieldTexture& p, FieldTexture& scratch, const Level& coarse);
    void restrictInto(Level& coarse, const Level& fine);

    GpuPath    path_;
    GridKernel faces_, coarsenFaces_, smooth_, residualFine_, residual_, restrict_, balance_, correct_;
    std::vector<std::unique_ptr<Level>> levels_;
};

} // namespace smoke::gpu
