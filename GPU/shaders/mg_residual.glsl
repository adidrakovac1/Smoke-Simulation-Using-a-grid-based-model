#include "grid.glsl"
#include "mg_operator.glsl"
// What is still wrong on a coarse level:  r = rhs - A p.
uniform sampler3D pressure;
uniform sampler3D rhs;

vec4 cellValue(ivec3 c) {
    if (!isInterior(c)) return vec4(0.0);
    vec3 lo, hi;
    openFaces(c, lo, hi);
    float total = dot(lo + hi, vec3(1.0));
    if (total <= 0.0) return vec4(0.0);
    float ap = neighbourSum(pressure, c, lo, hi) - total * texelFetch(pressure, c, 0).r;
    return vec4(texelFetch(rhs, c, 0).r - ap, 0.0, 0.0, 0.0);
}
