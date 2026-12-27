#include "grid.glsl"
#include "cells.glsl"
#include "trace.glsl"
#include "gap.glsl"
// Stage 5 for the colour of the smoke (D32): everything that advect_scalars.glsl does to the density, in the same order,
// so the amount in tint.a stays equal to the density.
uniform sampler3D tint;
uniform sampler3D scalars;  // before this step, only for gaps
uniform sampler3D velocity;
uniform float dt;
uniform bool  fade;
uniform float fadeFactor, fadeFloor, filterFactor, outflowFactor;

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    uint  type = cellType(c);
    if (type == SOLID) return vec4(0.0);
    vec4 t = sampleTrilinear(tint, backTrace(c, texelFetch(velocity, c, 0).xyz, dt));
    if (hasGaps) {
        vec2 here = texelFetch(scalars, c, 0).rg;
        for (int n = 0; n < 6; ++n) {
            ivec3 other = behindGap(c, NEIGHBOUR[n]);
            if (other == c) continue;
            t += gapExchange(c, here, texelFetch(scalars, other, 0).rg, dt) * (texelFetch(tint, other, 0) - texelFetch(tint, c, 0));
        }
        t = max(t, vec4(0.0));
    }
    if (fade) {
        t *= fadeFactor;
        if (t.a < fadeFloor) t = vec4(0.0);
    }
    if (type == POROUS) t *= filterFactor;
    if (type == OUTFLOW) t *= outflowFactor;
    return t;
}
