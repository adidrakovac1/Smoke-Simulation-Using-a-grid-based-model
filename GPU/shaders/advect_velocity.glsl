#include "grid.glsl"
#include "trace.glsl"
// Stage 3: the velocity is carried by itself (Stam 1999, section 2.2).
uniform sampler3D velocity;
uniform float     dt;

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    vec3  p = backTrace(c, texelFetch(velocity, c, 0).xyz, dt);
    return vec4(wallSign(ghost) * sampleTrilinear(velocity, p).xyz, 0.0);
}
