#include "grid.glsl"
#include "cells.glsl"
#include "curl.glsl"
#include "confinement_rule.glsl"
#include "solid_rule.glsl"
// Stage 2c and the obstacles in one pass: confinement.glsl followed by solid_velocity.glsl. A solid cell computes the new
// velocity of its open neighbours itself, as in gradient_solids.glsl.
uniform float dragFactor;  // of porous cells: 1 / (1 + dt sigma)

vec3 air(ivec3 c) {
    vec3 u = confined(c);
    return cellType(c) == POROUS ? dragFactor * u : u;
}

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    return vec4(wallSign(ghost) * (isSolid(c) ? solidVelocity(c) : air(c)), 0.0);
}
