#include "grid.glsl"
// A moving body uncovered some cells (D23, fillUncoveredCells on the CPU): they take the mean of the neighbours
// that already have a value. fillPass is prepared from the old and new cells (GpuSolver::setObstacles):
// 0 = has a value, n = gets it in pass n, 254 = uncovered but never filled, 255 = solid.
uniform sampler3D  scalars;
uniform usampler3D fillPass;
uniform uint       currentPass;

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    if (texelFetch(fillPass, c, 0).r != currentPass) return texelFetch(scalars, c, 0);
    vec4  sum = vec4(0.0);
    float found = 0.0;
    for (int axis = 0; axis < 3; ++axis)
        for (int side = -1; side <= 1; side += 2) {
            ivec3 from = c;
            from[axis] += side;
            if (!isInterior(from) || texelFetch(fillPass, from, 0).r >= currentPass) continue;
            sum   += texelFetch(scalars, from, 0);
            found += 1.0;
        }
    return found > 0.0 ? sum / found : texelFetch(scalars, c, 0);
}
