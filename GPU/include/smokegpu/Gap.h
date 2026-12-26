#pragma once

namespace smoke::gpu {

/// Narrow gaps, e.g. around a closed door (D35, shaders/gap.glsl). A gap cell is a Porous cell that ObstacleGrid::setMoving
/// was called for; for porous cells that mark has no other meaning. The flow sees it as solid; smoke and heat are exchanged
/// between the air on both sides, driven by buoyancy only. Only on the GPU: the CPU solver sees an ordinary porous cell.
struct Gap {
    float share       = 0.0f;     ///< width of the gap / cell size
    float neutralLow  = 0.0f;     ///< height of the middle of the doors, cells; smoke leaves only above it
    float neutralHigh = 1.0e9f;   ///< the same for a second storey
};

} // namespace smoke::gpu
