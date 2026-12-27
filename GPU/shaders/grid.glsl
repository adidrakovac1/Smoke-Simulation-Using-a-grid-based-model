// The grid and its walls (MATH.md, section 6). Included by the stage formulas.
//
// The CPU fills the ghost layer in a separate step (setBoundary: x walls, then y, then z). Those three passes
// give every ghost cell, edges and corners included, the value of the NEAREST INTERIOR cell, times -1 for every
// wall that is normal to a velocity component. So here a formula simply computes the nearest interior cell and
// applies the sign: one pass writes the interior and its ghost layer.

uniform ivec3 gridSize;  // interior cells nx, ny, nz

const ivec3 DX = ivec3(1, 0, 0);
const ivec3 DY = ivec3(0, 1, 0);
const ivec3 DZ = ivec3(0, 0, 1);

ivec3 nearestInterior(ivec3 c) { return clamp(c, ivec3(1), gridSize); }

// -1 for the components whose wall the ghost cell g lies behind, +1 otherwise.
vec3 wallSign(ivec3 g) { return mix(vec3(1.0), vec3(-1.0), notEqual(g, nearestInterior(g))); }

bool isInterior(ivec3 c) { return all(greaterThanEqual(c, ivec3(1))) && all(lessThanEqual(c, gridSize)); }
