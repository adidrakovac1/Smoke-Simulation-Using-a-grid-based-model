#include "grid.glsl"
// Multigrid, coarsest level only: with closed walls the equation has a solution only when the right-hand side sums
// to zero (what flows out of one cell flows into another). Obstacles leave a small excess; spread over the air it is
// removed here, otherwise the pressure would drift by a constant in every cycle. The grid is tiny, so every cell can
// add everything up by itself.
uniform sampler3D rhs;
uniform sampler3D faces;

vec4 cellValue(ivec3 c) {
    if (!isInterior(c)) return vec4(0.0);
    float sum = 0.0, air = 0.0;
    for (int k = 1; k <= gridSize.z; ++k)
        for (int j = 1; j <= gridSize.y; ++j)
            for (int i = 1; i <= gridSize.x; ++i) {
                sum += texelFetch(rhs, ivec3(i, j, k), 0).r;
                air += texelFetch(faces, ivec3(i, j, k), 0).w;
            }
    float share = air > 0.0 ? sum / air : 0.0;
    return vec4(texelFetch(rhs, c, 0).r - share * texelFetch(faces, c, 0).w, 0.0, 0.0, 0.0);
}
