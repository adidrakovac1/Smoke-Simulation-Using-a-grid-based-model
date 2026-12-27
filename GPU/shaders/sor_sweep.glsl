#include "grid.glsl"
#include "sor_layout.glsl"
// Red-black SOR (MATH.md, section 5.1), one colour, four cells at a time (D36). The same numbers as pressure.glsl.
//
// The solid cells next to air (extend_into_solids.glsl) need no pass of their own: a solid cell takes the mean of open
// cells of the OTHER colour. A black one can do that right here, because the red cells of this iteration are finished.
// A red one waits for the black cells: it does it at the start of the next red sweep (extendRed), and after the last
// iteration in sor_unpack.glsl. Nobody reads it in between.
uniform sampler3D own;    // this colour before the sweep
uniform sampler3D other;  // the other colour
uniform sampler3D rhs;    // the divergence in the cells of this colour
uniform sampler3D walls;  // sor_walls.glsl, for this colour
uniform int       colour;  // 0 = red, 1 = black
uniform float     omega;
uniform bool      skipSolids;  // D32, as in pressure.glsl
uniform bool      obstacles;
uniform bool      extendRed;

vec4 cellValue(ivec3 h) {
    ivec4 x = cellsX(h, colour), z = cellsZ(h);
    ivec3 last = ivec3((gridSize.x + 1) >> 1, gridSize.y + 1, (gridSize.z + 1) >> 2);
    vec4  old   = texelFetch(own, h, 0);
    vec4  here  = texelFetch(other, h, 0);
    vec4  left  = texelFetch(other, ivec3(max(h.x - 1, 0), h.yz), 0);
    vec4  right = texelFetch(other, ivec3(min(h.x + 1, last.x), h.yz), 0);
    float below = texelFetch(other, ivec3(h.xy, max(h.z - 1, 0)), 0).w;
    float above = texelFetch(other, ivec3(h.xy, min(h.z + 1, last.z)), 0).x;

    // The neighbours of the four cells in the order of NEIGHBOUR. A ghost cell has the value of its nearest interior cell,
    // which is the cell itself (see the last lines).
    bvec4 odd = equal(x & 1, ivec4(1));
    vec4  a[6];
    a[0] = mix(left, here, odd);
    a[1] = mix(here, right, odd);
    a[2] = texelFetch(other, h - DY, 0);
    a[3] = texelFetch(other, h + DY, 0);
    a[4] = vec4(below, here.xyz);
    a[5] = vec4(here.yzw, above);

    vec4 code = obstacles ? texelFetch(walls, h, 0) : vec4(0.0);
    bvec4 solid = greaterThan(code, vec4(0.5));
    bvec4 done  = bvec4(false);
    if (any(solid)) {
        ivec4 bits = ivec4(code + 0.5);
        vec4  sum = vec4(0.0), found = vec4(0.0);
        for (int n = 0; n < 6; ++n) {
            bvec4 open = notEqual(bits & (1 << n), ivec4(0));
            sum   += mix(vec4(0.0), a[n], open);
            found += vec4(open);
        }
        bvec4 atAir = greaterThan(found, vec4(0.5));
        if (colour == 1 || extendRed) old = mix(old, sum / max(found, 1.0), atAir);
        if (skipSolids) done = solid;
        else if (colour == 1) done = atAir;
    }
    vec4 s = mix(a[0], old, equal(x, ivec4(1))) + mix(a[1], old, equal(x, ivec4(gridSize.x))) +
             (h.y == 1 ? old : a[2]) + (h.y == gridSize.y ? old : a[3]) +
             mix(a[4], old, equal(z, ivec4(1))) + mix(a[5], old, equal(z, ivec4(gridSize.z)));
    vec4 gs = (s - texelFetch(rhs, h, 0)) / 6.0;
    return mix(old + omega * (gs - old), old, done);
}
