#include "grid.glsl"
#include "curl.glsl"
#include "confinement_rule.glsl"
// Stage 2c without obstacles.

vec4 cellValue(ivec3 ghost) { return vec4(wallSign(ghost) * confined(nearestInterior(ghost)), 0.0); }
