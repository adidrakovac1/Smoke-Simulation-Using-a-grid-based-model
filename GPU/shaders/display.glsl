// The density without the ghost layer, for drawing (G4): texel (0,0,0) is interior cell (1,1,1).
uniform sampler3D scalars;

vec4 cellValue(ivec3 c) { return vec4(texelFetch(scalars, c + 1, 0).r, 0.0, 0.0, 0.0); }
