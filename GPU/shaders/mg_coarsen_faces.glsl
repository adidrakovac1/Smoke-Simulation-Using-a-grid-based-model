#include "grid.glsl"
// Multigrid: the faces of a coarse cell, made of 2 x 2 x 2 fine cells. A coarse face is made of 4 fine faces and
// gets the open SHARE of its area; w is the share of the volume that is air. A wall one cell thick therefore stays
// closed on every level, and a door stays partly open. (Glimberg et al. 2009, section 2.3, mark the coarse cell as
// solid when any of the 8 is; that also never loses a wall, but it closes narrow doors and windows.)
// Fine cells past the end of a grid with an odd size count as closed.

uniform sampler3D fine;
uniform ivec3     fineSize;

vec4 at(ivec3 f) { return all(lessThanEqual(f, fineSize)) ? texelFetch(fine, f, 0) : vec4(0.0); }

vec4 cellValue(ivec3 c) {
    if (!isInterior(c)) return vec4(0.0);
    ivec3 last = 2 * c;  // coarse cell c = fine cells 2c - 1 and 2c on every axis
    vec4  sum = vec4(0.0);
    for (int a = 0; a <= 1; ++a)
        for (int b = 0; b <= 1; ++b) {
            sum.x += at(last - ivec3(0, a, b)).x;
            sum.y += at(last - ivec3(a, 0, b)).y;
            sum.z += at(last - ivec3(a, b, 0)).z;
            sum.w += at(last - ivec3(0, a, b)).w + at(last - ivec3(1, a, b)).w;
        }
    return sum * vec4(0.25, 0.25, 0.25, 0.125);
}
