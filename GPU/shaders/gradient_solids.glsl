#include "grid.glsl"
#include "cells.glsl"
#include "solid_rule.glsl"
// Stage 4c and the obstacles in one pass: gradient.glsl followed by solid_velocity.glsl. A solid cell needs the new velocity
// of its open neighbours, so it computes their gradient itself; there are few such cells.
uniform sampler3D velocity;
uniform sampler3D pressure;

float p(ivec3 c) { return texelFetch(pressure, c, 0).r; }

vec3 air(ivec3 c) {
    vec3 g = 0.5 * vec3(p(c + DX) - p(c - DX), p(c + DY) - p(c - DY), p(c + DZ) - p(c - DZ));
    return texelFetch(velocity, c, 0).xyz - g;
}

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    return vec4(wallSign(ghost) * (isSolid(c) ? solidVelocity(c) : air(c)), 0.0);
}
