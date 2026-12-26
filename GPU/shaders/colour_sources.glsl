#include "grid.glsl"
#include "cells.glsl"
#include "source_shape.glsl"
// Stage 1 for the colour of the smoke (D32). tint = (colour * amount, amount), where amount is the density that came
// from coloured sources. Multiplied by the amount, a colour can be added, moved and averaged like the density itself.

uniform sampler3D tint;
uniform vec4      sourceColour[8];

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    if (isSolid(c)) return vec4(0.0);
    vec4 value = texelFetch(tint, c, 0);
    for (int n = 0; n < sourceCount; ++n)
        value += sourceWeight(n, c) * sourceRate[n].x * vec4(sourceColour[n].rgb, 1.0);
    return value;
}
