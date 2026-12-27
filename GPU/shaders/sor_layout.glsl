// Packed storage for red-black SOR (D36). Needs grid.glsl. One texture per colour, four cells in one RGBA texel:
//   component m of texel (X, j, K) of colour q is the padded cell  k = 4K + m,  i = 2X + ((j + k + q) % 2).
// All six neighbours of a cell have the other colour. For the four cells of a texel they lie in seven texels of the
// other texture, so a sweep fetches a few texels for four cells instead of about nine for each of them.

// i, and k of the four cells of texel h
ivec4 cellsX(ivec3 h, int q) { return 2 * h.x + ((h.y + q + ivec4(0, 1, 2, 3)) & 1); }
ivec4 cellsZ(ivec3 h)        { return 4 * h.z + ivec4(0, 1, 2, 3); }

// One cell of a packed texture; the caller knows that c has the colour of this texture.
float cellOf(sampler3D packedField, ivec3 c) { return texelFetch(packedField, ivec3(c.x >> 1, c.y, c.z >> 2), 0)[c.z & 3]; }
