#include "grid.glsl"
#include "cells.glsl"
// Stage 1: smoke and heat sources (add_source in Stam 2003; MATH.md, section 3; D22, D23 soft rim).
// Then no smoke and no heat inside obstacles. scalars = (density, temperature).

uniform sampler3D scalars;
uniform float ambientTemp;
uniform int   sourceCount;
uniform vec4  sourceSphere[8];  // centre in cell coordinates, radius in cells
uniform vec4  sourceRate[8];    // dt * densityRate, dt * temperatureRate, inner radius, 1 = has a soft rim

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    if (isSolid(c)) return vec4(0.0, ambientTemp, 0.0, 0.0);
    vec2 value = texelFetch(scalars, c, 0).rg;
    for (int n = 0; n < sourceCount; ++n) {
        precise vec3  d  = vec3(c) - sourceSphere[n].xyz;
        precise float d2 = d.x * d.x + d.y * d.y + d.z * d.z;  // precise: the same cells as on the CPU
        float radius = sourceSphere[n].w, inner = sourceRate[n].z;
        if (d2 > radius * radius) continue;
        float weight = 1.0;
        if (sourceRate[n].w > 0.0 && d2 > inner * inner) {
            float t = (radius - sqrt(d2)) / (radius - inner);
            weight = t * t * (3.0 - 2.0 * t);
        }
        value += weight * sourceRate[n].xy;
    }
    return vec4(value, 0.0, 0.0);
}
