#include "grid.glsl"
#include "cells.glsl"
// Stage 2a: buoyancy (Fedkiw et al. 2001, eq. 8) and fans (D22, D23; MATH.md, section 3, "Ventilator").

uniform sampler3D velocity;
uniform sampler3D scalars;
uniform float dt, buoyancyAlpha, buoyancyBeta, ambientTemp;
uniform int   fanCount;
uniform vec4  fanCentre[8];  // centre of the face in cell coordinates, radius in cells
uniform vec4  fanAxis[8];    // unit direction, reach in cells
uniform vec4  fanBlow[8];    // speed, share of the gap closed in this step, spread, 1 = stopped by solid cells

uniform bool  fanSeenFromMiddle;  // FanJet.h
uniform float fanRimBoost;

#ifdef DUCTS  // a variant of its own, so that nothing changes without ducts
#include "ducts.glsl"
#endif

// Is there a solid cell between the fan's face (point from) and the cell? The first 2.5 cells are skipped: the
// fan's own body may be there. Same walk as hiddenBySolid in Solver/src/stages/Forces.cpp.
bool hiddenBySolid(vec3 from, vec3 cell) {
    vec3  way = cell - from;
    float len = length(way);
    for (float t = 2.5; t < len; t += 1.0) {
        ivec3 p = ivec3(floor(from + way * (t / len) + 0.5));
        if (isInterior(p) && isSolid(p)) return true;
    }
    return false;
}

vec4 cellValue(ivec3 ghost) {
    ivec3 c = nearestInterior(ghost);
    vec3  u = texelFetch(velocity, c, 0).xyz;
    vec2  s = texelFetch(scalars, c, 0).rg;
    u.y += dt * (-buoyancyAlpha * s.x + buoyancyBeta * (s.y - ambientTemp));

    for (int f = 0; f < fanCount; ++f) {
        vec3  n = fanAxis[f].xyz, d = vec3(c) - fanCentre[f].xyz;
        float radius = fanCentre[f].w, reach = fanAxis[f].w, spread = fanBlow[f].z;
        float a = dot(d, n);
        if (a < 0.0 || a > reach) continue;
        float rc = radius + spread * a;
        float off2 = dot(d, d) - a * a;  // squared distance from the axis
        if (off2 > rc * rc) continue;
        float target = fanBlow[f].x * (1.0 - a / reach);
        if (spread > 0.0) target *= radius / rc;
        float along = dot(u, n);
        if (along >= target) continue;  // already at least as fast: the fan does not brake it
        vec3 from = fanCentre[f].xyz;
        if (!fanSeenFromMiddle) from += (radius / rc) * (d - a * n);
        if (fanBlow[f].w > 0.0 && hiddenBySolid(from, vec3(c))) continue;
        u += min(1.0, fanBlow[f].y * (1.0 + fanRimBoost * off2 / (rc * rc))) * (target - along) * n;
    }
#ifdef DUCTS
    u = ductForces(c, u, dt);
#endif
    return vec4(wallSign(ghost) * u, 0.0);
}
