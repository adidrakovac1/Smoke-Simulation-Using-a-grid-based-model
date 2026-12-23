#include "grid.glsl"
#include "curl.glsl"
// Stage 2c: vorticity confinement (Fedkiw et al. 2001, eq. 10 and 11): N = grad|w| / |grad|w||, u += eps dt (N x w).
uniform sampler3D velocity;
uniform sampler3D magnitude;
uniform float     epsilonDt;

float m(ivec3 c) { return texelFetch(magnitude, c, 0).r; }

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    vec3  g = 0.5 * vec3(m(c + DX) - m(c - DX), m(c + DY) - m(c - DY), m(c + DZ) - m(c - DZ));
    float len = length(g);
    vec3  u = texelFetch(velocity, c, 0).xyz + (epsilonDt / (len > 0.0 ? len : 1.0)) * cross(g, curl(velocity, c));
    return vec4(wallSign(ghost) * u, 0.0);
}
