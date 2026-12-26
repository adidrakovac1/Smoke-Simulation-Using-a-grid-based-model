#include "grid.glsl"
#include "cells.glsl"
#include "source_shape.glsl"
// Stage 1: smoke and heat sources (add_source in Stam 2003; MATH.md, section 3; D22, D23 soft rim).
// Then no smoke and no heat inside obstacles. scalars = (density, temperature).

uniform sampler3D scalars;
uniform float ambientTemp;

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    if (isSolid(c)) return vec4(0.0, ambientTemp, 0.0, 0.0);
    vec2 value = texelFetch(scalars, c, 0).rg;
    for (int n = 0; n < sourceCount; ++n) value += sourceWeight(n, c) * sourceRate[n].xy;
    return vec4(value, 0.0, 0.0);
}
