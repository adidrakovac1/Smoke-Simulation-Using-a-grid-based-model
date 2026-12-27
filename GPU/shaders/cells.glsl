// Obstacles (OBSTACLES.md): one byte per cell, written by GpuSolver::setObstacles. Needs grid.glsl.

uniform usampler3D cells;

const uint FLUID = 0u, SOLID = 1u, POROUS = 2u, OUTFLOW = 3u;  // smoke::CellType
const uint MOVING_BIT = 4u;
const uint GAP_BIT    = 8u;  // a solid cell with a narrow gap in it (D35), see gap.glsl

uint cellType(ivec3 c)  { return texelFetch(cells, c, 0).r & 3u; }
bool isSolid(ivec3 c)   { return cellType(c) == SOLID; }
bool isMoving(ivec3 c)  { return (texelFetch(cells, c, 0).r & MOVING_BIT) != 0u; }
bool isGap(ivec3 c)     { return (texelFetch(cells, c, 0).r & GAP_BIT) != 0u; }
// A neighbour a solid surface cell takes its value from: inside the box and not solid.
bool isOpen(ivec3 c)    { return isInterior(c) && !isSolid(c); }

const ivec3 NEIGHBOUR[6] = ivec3[6](ivec3(-1, 0, 0), ivec3(1, 0, 0), ivec3(0, -1, 0), ivec3(0, 1, 0),
                                    ivec3(0, 0, -1), ivec3(0, 0, 1));
