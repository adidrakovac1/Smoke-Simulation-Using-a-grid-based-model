#include "grid.glsl"
#include "cells.glsl"
#include "sor_layout.glsl"
// What a sweep has to know about the obstacles, packed like the pressure, made once per change of the obstacles:
// 0 for a cell that is not solid, else 64 + a bit (1, 2, 4, ... in the order of NEIGHBOUR) for every open neighbour.
uniform int colour;

vec4 cellValue(ivec3 h) {
    ivec4 x = cellsX(h, colour), z = cellsZ(h);
    vec4  code = vec4(0.0);
    for (int m = 0; m < 4; ++m) {
        ivec3 c = ivec3(x[m], h.y, z[m]);
        if (!isInterior(c) || !isSolid(c)) continue;
        code[m] = 64.0;
        for (int n = 0; n < 6; ++n)
            if (isOpen(c + NEIGHBOUR[n])) code[m] += float(1 << n);
    }
    return code;
}
