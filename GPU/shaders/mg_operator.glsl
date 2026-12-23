// Multigrid: the pressure equation on every level, in that level's own cell units. Needs grid.glsl. On the finest
// level the shares are 0 or 1 and rhs is the divergence.
//     sum over the 6 faces of  open * (p(neighbour) - p(c))  =  rhs(c)

uniform sampler3D faces;

// Open shares of the faces towards -x, -y, -z (lo) and +x, +y, +z (hi).
void openFaces(ivec3 c, out vec3 lo, out vec3 hi) {
    hi = texelFetch(faces, c, 0).xyz;
    lo = vec3(texelFetch(faces, c - DX, 0).x, texelFetch(faces, c - DY, 0).y, texelFetch(faces, c - DZ, 0).z);
}

float neighbourSum(sampler3D p, ivec3 c, vec3 lo, vec3 hi) {
    return lo.x * texelFetch(p, c - DX, 0).r + hi.x * texelFetch(p, c + DX, 0).r +
           lo.y * texelFetch(p, c - DY, 0).r + hi.y * texelFetch(p, c + DY, 0).r +
           lo.z * texelFetch(p, c - DZ, 0).r + hi.z * texelFetch(p, c + DZ, 0).r;
}
