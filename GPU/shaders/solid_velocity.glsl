#include "grid.glsl"
#include "cells.glsl"
// No flow through obstacles (OBSTACLES.md, section 4; reflectVelocityIntoSolids and applyPorousDrag on the CPU).
//   inside an obstacle: the velocity of the body (0 when it stands still);
//   a solid cell next to air: the mean of what each open neighbour asks for, i.e. its velocity with the component
//   normal to the surface negated, so the normal velocity ON the surface is that of the body;
//   a porous cell: slowed down by dragFactor.

uniform sampler3D velocity;
uniform float     dragFactor;    // 1 / (1 + dt sigma); 1 = no drag in this pass
uniform vec3      bodyVelocity;  // cells/s

vec3 air(ivec3 c) {
    vec3 u = texelFetch(velocity, c, 0).xyz;
    return cellType(c) == POROUS ? u * dragFactor : u;
}

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    vec3  u;
    if (isSolid(c)) {
        vec3  body = isMoving(c) ? bodyVelocity : vec3(0.0);
        vec3  sum = vec3(0.0);
        float found = 0.0;
        for (int n = 0; n < 6; ++n) {
            ivec3 from = c + NEIGHBOUR[n];
            if (!isOpen(from)) continue;
            vec3 normal = abs(vec3(NEIGHBOUR[n]));
            sum   += (1.0 - 2.0 * normal) * air(from) + 2.0 * normal * body;
            found += 1.0;
        }
        u = found > 0.0 ? sum / found : body;
    } else {
        u = air(c);
    }
    return vec4(wallSign(ghost) * u, 0.0);
}
