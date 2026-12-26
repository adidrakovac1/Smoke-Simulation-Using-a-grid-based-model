#include "grid.glsl"
#include "curl.glsl"
// Stage 2b: |curl u|, needed at the neighbours by confinement.glsl.
uniform sampler3D velocity;

vec4 cellValue(ivec3 ghost) { return vec4(length(curl(velocity, nearestInterior(ghost))), 0.0, 0.0, 0.0); }
