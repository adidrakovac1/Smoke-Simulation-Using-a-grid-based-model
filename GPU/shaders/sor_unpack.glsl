#include "grid.glsl"
#include "cells.glsl"
#include "sor_layout.glsl"
// Puts the two colours of the pressure back into one texture with its ghost layer. The red solid cells next to air get
// their value here, from the finished black cells.
uniform sampler3D red;
uniform sampler3D black;
uniform bool      obstacles;

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    if (((c.x + c.y + c.z) & 1) == 1) return vec4(cellOf(black, c), 0.0, 0.0, 0.0);
    if (obstacles && isSolid(c)) {
        float sum = 0.0, found = 0.0;
        for (int n = 0; n < 6; ++n)
            if (isOpen(c + NEIGHBOUR[n])) {
                sum   += cellOf(black, c + NEIGHBOUR[n]);
                found += 1.0;
            }
        if (found > 0.0) return vec4(sum / found, 0.0, 0.0, 0.0);
    }
    return vec4(cellOf(red, c), 0.0, 0.0, 0.0);
}
