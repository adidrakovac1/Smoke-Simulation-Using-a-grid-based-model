#include "grid.glsl"
#include "cells.glsl"
// Multigrid, finest level (D30, GPU/README.md, section 6): which faces of a cell are open.
// Output: (open to c + DX, open to c + DY, open to c + DZ, not solid), each 0 or 1. Walls of the box are closed.

float open(ivec3 a, ivec3 b) { return isOpen(a) && isOpen(b) ? 1.0 : 0.0; }

vec4 cellValue(ivec3 c) {
    return vec4(open(c, c + DX), open(c, c + DY), open(c, c + DZ), isOpen(c) ? 1.0 : 0.0);
}
