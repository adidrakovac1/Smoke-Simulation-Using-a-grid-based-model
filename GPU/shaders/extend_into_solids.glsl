#include "grid.glsl"
#include "cells.glsl"
// A solid cell next to air takes the mean of its open neighbours, so the difference across the obstacle surface is
// zero (dp/dn = 0, like the ghost layer at a wall). Used for the pressure and for (density, temperature).

uniform sampler3D field;
uniform bool      refreshGhost;  // the scalars keep their old ghost layer here, as on the CPU

vec4 cellValue(ivec3 ghost) {
    ivec3 c = refreshGhost ? nearestInterior(ghost) : ghost;
    if (isInterior(c) && isSolid(c)) {
        vec4  sum = vec4(0.0);
        float found = 0.0;
        for (int n = 0; n < 6; ++n)
            if (isOpen(c + NEIGHBOUR[n])) {
                sum   += texelFetch(field, c + NEIGHBOUR[n], 0);
                found += 1.0;
            }
        if (found > 0.0) return sum / found;
    }
    return texelFetch(field, c, 0);
}
