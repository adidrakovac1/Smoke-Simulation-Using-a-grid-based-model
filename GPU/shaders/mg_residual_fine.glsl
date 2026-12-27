#include "grid.glsl"
#include "cells.glsl"
// Only for measurements of Jacobi and red-black SOR: what is still wrong in the equation they solve,
//  r = divergence - laplacian(p),  0 in solid cells. The solid cells of
// p must hold the mean of their open neighbours (extend_into_solids.glsl), as in the reference solver.
uniform sampler3D pressure;
uniform sampler3D divergence;

float p(ivec3 c) { return texelFetch(pressure, c, 0).r; }

vec4 cellValue(ivec3 c) {
    if (!isOpen(c)) return vec4(0.0);
    float lap = p(c - DX) + p(c + DX) + p(c - DY) + p(c + DY) + p(c - DZ) + p(c + DZ) - 6.0 * p(c);
    return vec4(texelFetch(divergence, c, 0).r - lap, 0.0, 0.0, 0.0);
}
