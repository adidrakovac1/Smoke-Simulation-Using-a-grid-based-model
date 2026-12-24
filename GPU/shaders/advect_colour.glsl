#include "grid.glsl"
#include "cells.glsl"
#include "trace.glsl"
// Stage 5 for the colour of the smoke (D32): everything that advect_scalars.glsl does to the density, in the same order,
// so the amount in tint.a stays equal to the density.
uniform sampler3D tint;
uniform sampler3D velocity;
uniform float dt;
uniform bool  fade;
uniform float fadeFactor, fadeFloor, filterFactor, outflowFactor;

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    uint  type = cellType(c);
    if (type == SOLID) return vec4(0.0);
    vec4 t = sampleTrilinear(tint, backTrace(c, texelFetch(velocity, c, 0).xyz, dt));
    if (fade) {
        t *= fadeFactor;
        if (t.a < fadeFloor) t = vec4(0.0);
    }
    if (type == POROUS) t *= filterFactor;
    if (type == OUTFLOW) t *= outflowFactor;
    return t;
}
