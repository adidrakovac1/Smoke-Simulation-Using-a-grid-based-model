#include "grid.glsl"
// Stage 4c: u -= grad p, which removes (most of) the divergence.
uniform sampler3D velocity;
uniform sampler3D pressure;

float p(ivec3 c) { return texelFetch(pressure, c, 0).r; }

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    vec3  g = 0.5 * vec3(p(c + DX) - p(c - DX), p(c + DY) - p(c - DY), p(c + DZ) - p(c - DZ));
    return vec4(wallSign(ghost) * (texelFetch(velocity, c, 0).xyz - g), 0.0);
}
