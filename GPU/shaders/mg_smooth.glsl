#include "grid.glsl"
#include "mg_operator.glsl"
// Multigrid: one red or black sweep on a coarse level (the same relaxation as pressure.glsl, with open shares).
uniform sampler3D pressure;
uniform sampler3D rhs;
uniform int       colour;
uniform float     omega;

vec4 cellValue(ivec3 c) {
    float old = texelFetch(pressure, c, 0).r;
    if (((c.x + c.y + c.z) & 1) != colour) return vec4(old, 0.0, 0.0, 0.0);
    vec3 lo, hi;
    openFaces(c, lo, hi);
    float total = dot(lo + hi, vec3(1.0));
    if (total <= 0.0) return vec4(0.0);  // no open face: nothing to solve
    float gs = (neighbourSum(pressure, c, lo, hi) - texelFetch(rhs, c, 0).r) / total;
    return vec4(old + omega * (gs - old), 0.0, 0.0, 0.0);
}
