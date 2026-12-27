#include "grid.glsl"
// Cells a moving body has just left keep moving with it (see uncover_scalars.glsl).
uniform sampler3D  velocity;
uniform usampler3D fillPass;
uniform vec3       bodyVelocity;

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    uint  n = texelFetch(fillPass, c, 0).r;
    vec3  u = n > 0u && n < 255u ? bodyVelocity : texelFetch(velocity, c, 0).xyz;
    return vec4(wallSign(ghost) * u, 0.0);
}
