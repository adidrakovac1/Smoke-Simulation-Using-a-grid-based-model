#include "grid.glsl"
#include "cells.glsl"
// Multigrid: one red or black sweep on the finest level. Unlike pressure.glsl it leaves solid cells alone: they hold
// the mean of their open neighbours (extend_into_solids.glsl) until the next extension. pressure.glsl, like the CPU's
// red-black solver, also relaxes the solid cells, so the black sweep next to a wall reads a wrong value and the
// error stops falling at some point (measured on the house, GPU/README.md, section 6).
uniform sampler3D pressure;
uniform sampler3D divergence;
uniform int       colour;
uniform float     omega;

float p(ivec3 c) { return texelFetch(pressure, c, 0).r; }

vec4 cellValue(ivec3 ghost) {
    ivec3 c   = nearestInterior(ghost);
    float old = p(c);
    if (((c.x + c.y + c.z) & 1) != colour || isSolid(c)) return vec4(old, 0.0, 0.0, 0.0);
    float sum = p(c - DX) + p(c + DX) + p(c - DY) + p(c + DY) + p(c - DZ) + p(c + DZ);
    float gs  = (sum - texelFetch(divergence, c, 0).r) / 6.0;
    return vec4(old + omega * (gs - old), 0.0, 0.0, 0.0);
}
