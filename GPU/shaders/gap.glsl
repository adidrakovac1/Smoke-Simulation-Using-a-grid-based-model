// Narrow gaps, e.g. around a closed door (D35). Needs grid.glsl and cells.glsl.
//
// A gap is much narrower than a cell, so for the flow and the pressure its cells are solid. The smoke that gets through is
// exchanged here, between the two air cells on both sides of the gap: a share gapShare of the face is open, and the speed in
// it follows from the difference in buoyancy (Bernoulli): v = sqrt(2 |b1 - b2| H). H is the height above the neutral plane,
// the middle of the door, where the pressure on both sides is equal: above it the smoke is pushed out, most at the top;
// below it clean air goes into the room, so no smoke comes out there. Both cells use the same numbers, so what one side
// loses the other one gets. Without smoke behind the door nothing comes through; the more there is, the more does.

uniform bool  hasGaps;
uniform float gapShare;
uniform float gapNeutralLow, gapNeutralHigh;    // neutral planes of the two storeys, cells above the floor of the box
uniform float gapDensityLift, gapTemperatureLift;  // buoyancy per unit of density and of temperature, cells/s^2

const int LONGEST_GAP = 8;  // cells, through the door

// The air cell on the other side of a gap next to c in direction d; c itself when there is none.
ivec3 behindGap(ivec3 c, ivec3 d) {
    ivec3 p = c + d;
    if (!isInterior(p) || !isGap(p)) return c;
    for (int n = 0; n < LONGEST_GAP; ++n) {
        p += d;
        if (!isInterior(p)) return c;
        if (!isGap(p)) return isSolid(p) ? c : p;
    }
    return c;
}

// Share of the difference between two cells that is exchanged in one step. s = (density, temperature).
float gapExchange(ivec3 c, vec2 here, vec2 there, float dt) {
    float y = float(c.y) - 0.5, height = y - (y > gapNeutralHigh ? gapNeutralHigh : gapNeutralLow);
    if (height <= 0.0) return 0.0;
    vec2  d = here - there;
    float lift = abs(gapTemperatureLift * d.y - gapDensityLift * d.x);
    return min(gapShare * sqrt(2.0 * lift * height) * dt, 0.5);
}
