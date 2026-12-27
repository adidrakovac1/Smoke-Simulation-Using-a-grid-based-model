// Semi-Lagrangian back-trace and trilinear interpolation (Stam 1999, Stam 2003 advect(); MATH.md, section 4).
// Needs grid.glsl. h = 1 (D4), so the velocity is in cells per second.

vec3 backTrace(ivec3 c, vec3 velocity, float dt) {
    return clamp(vec3(c) - dt * velocity, vec3(0.5), vec3(gridSize) + 0.5);  // the box spans [0.5, n + 0.5]
}

// Written out instead of using the texture filter: that one has only 8 bits of weight precision on most GPUs.
vec4 sampleTrilinear(sampler3D f, vec3 p) {
    ivec3 i = ivec3(p);  // p >= 0.5, so this is floor(p)
    vec3 s1 = p - vec3(i), s0 = 1.0 - s1;
    return s0.z * (s0.y * (s0.x * texelFetch(f, i, 0)           + s1.x * texelFetch(f, i + DX, 0)) +
                   s1.y * (s0.x * texelFetch(f, i + DY, 0)      + s1.x * texelFetch(f, i + DX + DY, 0))) +
           s1.z * (s0.y * (s0.x * texelFetch(f, i + DZ, 0)      + s1.x * texelFetch(f, i + DX + DZ, 0)) +
                   s1.y * (s0.x * texelFetch(f, i + DY + DZ, 0) + s1.x * texelFetch(f, i + DX + DY + DZ, 0)));
}
