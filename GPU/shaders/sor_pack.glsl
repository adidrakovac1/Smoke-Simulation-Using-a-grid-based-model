#include "grid.glsl"
#include "sor_layout.glsl"
// The cells of one colour of a full texture, packed (sor_layout.glsl). For the pressure and its right side.
uniform sampler3D field;
uniform int       colour;

vec4 cellValue(ivec3 h) {
    ivec4 x = min(cellsX(h, colour), ivec4(gridSize.x + 1)), z = min(cellsZ(h), ivec4(gridSize.z + 1));
    vec4  v;
    for (int m = 0; m < 4; ++m) v[m] = texelFetch(field, ivec3(x[m], h.y, z[m]), 0).r;
    return v;
}
