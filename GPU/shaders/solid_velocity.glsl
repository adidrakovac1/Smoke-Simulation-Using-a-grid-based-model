#include "grid.glsl"
#include "cells.glsl"
#include "solid_rule.glsl"
// No flow through obstacles: solid cells follow solid_rule.glsl, a porous cell is slowed down by dragFactor
// (applyPorousDrag on the CPU).

uniform sampler3D velocity;
uniform float     dragFactor;    // 1 / (1 + dt sigma); 1 = no drag in this pass

vec3 air(ivec3 c) {
    vec3 u = texelFetch(velocity, c, 0).xyz;
    return cellType(c) == POROUS ? u * dragFactor : u;
}

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    return vec4(wallSign(ghost) * (isSolid(c) ? solidVelocity(c) : air(c)), 0.0);
}
