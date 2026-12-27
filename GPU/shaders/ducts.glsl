// Friction and the fan of a ventilation duct (D43, smokegpu/DuctAir.h), as in the HVAC model of FDS (NIST SP 1018). Needs velocity.
// FDS computes one velocity per duct:   rho L du/dt = ... + p_fan - 1/2 K rho |u| u,   K = f L / D.
// Here the duct is made of cells and the pressure solver joins them, so each cell gets its own part, per metre of length.

const int MAX_DUCTS = 4;
uniform int   ductCount;
uniform vec4  ductFirst[MAX_DUCTS];  // first cell inside, hydraulic diameter (m)
uniform vec4  ductLast[MAX_DUCTS];   // last cell inside, roughness (m)
uniform vec4  ductFan[MAX_DUCTS];    // first and last cell along x, acceleration with no flow (m/s^2), direction * greatest speed (m/s)
uniform vec4  ductFlowAt;            // per duct: the fan reads its flow between this cell and the next one along x
uniform float ductCell, ductViscosity;  // m, m^2/s

// Colebrook's friction factor, explicit form of Zigrang and Sylvester (FDS Technical Reference Guide, eq. 11.9). The lower
// limit of the Reynolds number is the one of FDS.
float frictionFactor(float speed, float diameter, float roughness) {
    float re = max(100.0, speed * diameter / ductViscosity), r = roughness / diameter / 3.7;
    float a  = log(6.9 / re + pow(r, 1.11)) / log(10.0);
    float b  = log(r - 4.518 / re * a) / log(10.0);
    return 0.25 / (b * b);
}

// Mean velocity (m/s) through the face between the sections i and i + 1, i.e. Q / area. One number for the whole fan: with
// the velocity of each cell instead, the push would differ across the duct and shake the air (explicit) or be far too small (implicit).
float meanVelocity(int n, int i) {
    ivec3 lo = ivec3(ductFirst[n].xyz), hi = ivec3(ductLast[n].xyz);
    float sum = 0.0;
    for (int z = lo.z; z <= hi.z; ++z)
        for (int y = lo.y; y <= hi.y; ++y)
            sum += texelFetch(velocity, ivec3(i, y, z), 0).x + texelFetch(velocity, ivec3(i + 1, y, z), 0).x;
    return 0.5 * sum * ductCell / float((hi.y - lo.y + 1) * (hi.z - lo.z + 1));
}

// u (cells/s) after the forces of the duct that cell c is in.
vec3 ductForces(ivec3 c, vec3 u, float dt) {
    for (int n = 0; n < ductCount; ++n) {
        if (any(lessThan(c, ivec3(ductFirst[n].xyz))) || any(greaterThan(c, ivec3(ductLast[n].xyz)))) continue;
        float diameter = ductFirst[n].w, speed = abs(u.x) * ductCell;
        u.x /= 1.0 + dt * frictionFactor(speed, diameter, ductLast[n].w) * speed / (2.0 * diameter);  // implicit
        int from = int(ductFan[n].x), to = int(ductFan[n].y);
        if (c.x < from || c.x > to) continue;
        float top   = ductFan[n].w;
        float share = clamp(meanVelocity(n, int(ductFlowAt[n])) / top, 0.0, 1.0);  // Q / Qmax, limited as in FDS (hvac.f90)
        u.x += sign(top) * dt * ductFan[n].z * (1.0 - share * share) / ductCell;
    }
    return u;
}
