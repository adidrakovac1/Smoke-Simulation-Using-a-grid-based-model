#include "grid.glsl"
#include "cells.glsl"
// Stage 4b: one sweep of  laplacian(p) = divergence  (MATH.md, sections 5 and 5.1).
//   colour = -1      Jacobi: every cell from the old values of its neighbours;
//   colour = 0 or 1  red-black SOR (D20): only cells with (i + j + k) % 2 == colour change, by omega times the
//                    Gauss-Seidel correction; the other colour is copied. Its neighbours all have the other
//                    colour, so reading the old texture gives the same result as the CPU's in-place update.
//   skipSolids       red-black only (D32): a solid cell keeps the mean of its open neighbours, which it got from
//                    extend_into_solids.glsl. Without this the first colour overwrites it with a value computed from
//                    inside the wall, and the air cells of the second colour then read that as the wall pressure.
uniform sampler3D pressure;
uniform sampler3D divergence;
uniform int       colour;
uniform float     omega;
uniform bool      skipSolids;

float p(ivec3 c) { return texelFetch(pressure, c, 0).r; }

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    if (colour >= 0 && ((c.x + c.y + c.z) & 1) != colour) return vec4(p(c), 0.0, 0.0, 0.0);
    if (skipSolids && isSolid(c)) return vec4(p(c), 0.0, 0.0, 0.0);
    float sum = p(c - DX) + p(c + DX) + p(c - DY) + p(c + DY) + p(c - DZ) + p(c + DZ);
    float gs  = (sum - texelFetch(divergence, c, 0).r) / 6.0;
    return vec4(colour >= 0 ? p(c) + omega * (gs - p(c)) : gs, 0.0, 0.0, 0.0);
}
