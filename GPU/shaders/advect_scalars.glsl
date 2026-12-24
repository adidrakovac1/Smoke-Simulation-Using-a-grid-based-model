#include "grid.glsl"
#include "cells.glsl"
#include "trace.glsl"
#include "gap.glsl"
// Stage 5: density and temperature are carried by the corrected velocity. Then, in the order of the CPU step:
// fading in the whole box (D25), nothing inside obstacles, filtering in porous cells, fading in the open air (D23).
uniform sampler3D scalars;
uniform sampler3D velocity;
uniform float dt, ambientTemp;
uniform bool  fade;
uniform float fadeFactor, fadeFloor;
uniform float filterFactor;   // porous cells, density only
uniform float outflowFactor;  // Outflow cells

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    uint  type = cellType(c);
    if (type == SOLID) return vec4(0.0, ambientTemp, 0.0, 0.0);
    vec2 s = sampleTrilinear(scalars, backTrace(c, texelFetch(velocity, c, 0).xyz, dt)).rg;
    if (hasGaps) {
        vec2 here = texelFetch(scalars, c, 0).rg;
        for (int n = 0; n < 6; ++n) {
            ivec3 other = behindGap(c, NEIGHBOUR[n]);
            if (other == c) continue;
            vec2 there = texelFetch(scalars, other, 0).rg;
            s += gapExchange(c, here, there, dt) * (there - here);
        }
        s.x = max(s.x, 0.0);
    }
    if (fade) {
        s.x *= fadeFactor;
        if (s.x < fadeFloor) s.x = 0.0;
        s.y = ambientTemp + (s.y - ambientTemp) * fadeFactor;
    }
    if (type == POROUS) s.x *= filterFactor;
    if (type == OUTFLOW) {
        s.x *= outflowFactor;
        s.y = ambientTemp + (s.y - ambientTemp) * outflowFactor;
    }
    return vec4(s, 0.0, 0.0);
}
