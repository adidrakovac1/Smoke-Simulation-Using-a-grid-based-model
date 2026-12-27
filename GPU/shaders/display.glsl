// A field without its ghost layer, for drawing (G4): texel (0,0,0) is interior cell (1,1,1). For the density (output R,
// so only the first value is kept) and for the colour of the smoke (output RGBA, D32).
uniform sampler3D field;

vec4 cellValue(ivec3 c) { return texelFetch(field, c + 1, 0); }
