// The velocity of a solid cell (OBSTACLES.md, section 4; reflectVelocityIntoSolids on the CPU). Needs grid.glsl, cells.glsl.
//   inside an obstacle: the velocity of the body (0 when it stands still);
//   a solid cell next to air: the mean of what each open neighbour asks for, i.e. its velocity with the component
//   normal to the surface negated, so the normal velocity ON the surface is that of the body;
// The file that includes this defines air(c), the velocity of an open cell.

uniform vec3 bodyVelocity;  // cells/s

vec3 air(ivec3 c);

vec3 solidVelocity(ivec3 c) {
    vec3  body = isMoving(c) ? bodyVelocity : vec3(0.0);
    vec3  sum = vec3(0.0);
    float found = 0.0;
    for (int n = 0; n < 6; ++n) {
        ivec3 from = c + NEIGHBOUR[n];
        if (!isOpen(from)) continue;
        vec3 normal = abs(vec3(NEIGHBOUR[n]));
        sum   += (1.0 - 2.0 * normal) * air(from) + 2.0 * normal * body;
        found += 1.0;
    }
    return found > 0.0 ? sum / found : body;
}
