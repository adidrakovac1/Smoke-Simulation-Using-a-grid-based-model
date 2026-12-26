#include "grid.glsl"
#include "cells.glsl"
#include "trace.glsl"
#include "solid_rule.glsl"
// Stage 3 and the obstacles in one pass: advect_velocity.glsl followed by solid_velocity.glsl. A solid cell traces its open
// neighbours back itself, as in gradient_solids.glsl.
uniform sampler3D velocity;
uniform float     dt;

vec3 air(ivec3 c) { return sampleTrilinear(velocity, backTrace(c, texelFetch(velocity, c, 0).xyz, dt)).xyz; }

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    return vec4(wallSign(ghost) * (isSolid(c) ? solidVelocity(c) : air(c)), 0.0);
}
