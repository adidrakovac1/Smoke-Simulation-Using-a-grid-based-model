// Vorticity w = curl u (central differences, h = 1; Fedkiw et al. 2001, eq. 9). Needs grid.glsl.
vec3 curl(sampler3D velocity, ivec3 c) {
    vec3 dx = texelFetch(velocity, c + DX, 0).xyz - texelFetch(velocity, c - DX, 0).xyz;
    vec3 dy = texelFetch(velocity, c + DY, 0).xyz - texelFetch(velocity, c - DY, 0).xyz;
    vec3 dz = texelFetch(velocity, c + DZ, 0).xyz - texelFetch(velocity, c - DZ, 0).xyz;
    return 0.5 * vec3(dy.z - dz.y, dz.x - dx.z, dx.y - dy.x);
}
