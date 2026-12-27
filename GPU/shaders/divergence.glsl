#include "grid.glsl"
// Stage 4a: divergence of the velocity (Stam 2003, project(); MATH.md, section 5).
uniform sampler3D velocity;

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    float d = 0.5 * (texelFetch(velocity, c + DX, 0).x - texelFetch(velocity, c - DX, 0).x +
                     texelFetch(velocity, c + DY, 0).y - texelFetch(velocity, c - DY, 0).y +
                     texelFetch(velocity, c + DZ, 0).z - texelFetch(velocity, c - DZ, 0).z);
    return vec4(d, 0.0, 0.0, 0.0);
}
