#include "grid.glsl"
// Multigrid: the residual of 8 fine cells becomes the right-hand side of one coarse cell. The mean over the coarse
// cell, times 4 because the coarse cells are twice as large and the equation is written in cell units (h^2):
// 4 * sum / 8.
uniform sampler3D residual;
uniform ivec3     fineSize;

vec4 cellValue(ivec3 c) {
    if (!isInterior(c)) return vec4(0.0);
    float sum = 0.0;
    for (int n = 0; n < 8; ++n) {
        ivec3 f = 2 * c - ivec3(n & 1, (n >> 1) & 1, n >> 2);
        if (all(lessThanEqual(f, fineSize))) sum += texelFetch(residual, f, 0).r;
    }
    return vec4(0.5 * sum, 0.0, 0.0, 0.0);
}
