#include "grid.glsl"
// Multigrid: add the correction found on the coarse level, p += e. Trilinear interpolation between the coarse
// cell that contains this cell (weight 3/4 per axis) and the next one on this cell's side (1/4). The second weight is
// multiplied by the open share of the face between them, so nothing is interpolated through a wall.
uniform sampler3D pressure;
uniform sampler3D coarse;       // e
uniform sampler3D coarseFaces;

float e(ivec3 c) { return texelFetch(coarse, c, 0).r; }

vec4 cellValue(ivec3 ghost) {
    ivec3 c      = nearestInterior(ghost);
    ivec3 parent = (c + 1) / 2;
    ivec3 side   = 2 * (1 - (c & 1)) - 1;  // odd fine cell: the neighbour below, even: the one above
    vec3  open;
    for (int axis = 0; axis < 3; ++axis) {
        ivec3 from = parent;
        if (side[axis] < 0) from[axis] -= 1;
        open[axis] = texelFetch(coarseFaces, from, 0)[axis];
    }
    vec3 t = 0.25 * open / (0.75 + 0.25 * open);
    ivec3 q = parent + side;
    float low  = mix(mix(e(parent), e(ivec3(q.x, parent.yz)), t.x),
                     mix(e(ivec3(parent.x, q.y, parent.z)), e(ivec3(q.xy, parent.z)), t.x), t.y);
    float high = mix(mix(e(ivec3(parent.xy, q.z)), e(ivec3(q.x, parent.y, q.z)), t.x),
                     mix(e(ivec3(parent.x, q.yz)), e(q), t.x), t.y);
    return vec4(texelFetch(pressure, c, 0).r + mix(low, high, t.z), 0.0, 0.0, 0.0);
}
