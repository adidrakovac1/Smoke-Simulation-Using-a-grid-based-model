#include "grid.glsl"
#include "cells.glsl"
// Smoke in a ventilation duct gives heat to the cold sheet metal (D43): dT/dt = -k (T - ambient),  k = 4 h / (density cp D), with
// h from Dittus and Boelter for cooling, Nu = h D / conductivity = 0.023 Re^0.8 Pr^0.3 (smokegpu/DuctAir.h). Run on the cells of one duct.
// The metal stays at the ambient temperature. The formula is for Re > 10 000, here faster than about 0.25 m/s; slower air uses it as well.
uniform sampler3D scalars;
uniform sampler3D velocity;
uniform float dt, ambientTemp;
uniform float reynoldsPerSpeed;  // Re = this * |u|, u in cells/s
uniform float coolingScale;      // k = this * Re^0.8

vec4 cellValue(ivec3 c) {
    vec2 s = texelFetch(scalars, c, 0).rg;
    if (isSolid(c)) return vec4(s, 0.0, 0.0);
    float k = coolingScale * pow(reynoldsPerSpeed * abs(texelFetch(velocity, c, 0).x), 0.8);
    s.y = ambientTemp + (s.y - ambientTemp) / (1.0 + dt * k);  // implicit
    return vec4(s, 0.0, 0.0);
}
