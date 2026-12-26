// The light that reaches the smoke, once per cell instead of once per sample of every view ray (D34). Used only for
// drawing (viz/src/VolumeRaymarchPass.cpp); the simulation does not read it.
//
// The same walk as lightReaching in viz/shaders/smoke_volume.frag: n steps from the centre of the cell towards the
// light, step j ends at reach * ((j + 1) / n)^2, and the result is exp(-extinction * density on the way).
uniform sampler3D density;     // interior cells only, linear filtering
uniform vec3  gridCells;       // size of the output: may be coarser than the density
uniform vec3  boxSize3;        // the box in world units
uniform vec3  toLight;         // unit vector
uniform float extinction;      // absorption * shadow strength
uniform int   lightSteps;      // at least 1

vec4 cellValue(ivec3 c) {
    vec3  p = (vec3(c) + 0.5) / gridCells;
    float reach = 0.5 * length(boxSize3), depth = 0.0;
    for (int j = 0; j < lightSteps; ++j) {
        float from = float(j) / float(lightSteps), to = float(j + 1) / float(lightSteps);
        from *= from * reach;
        to   *= to * reach;
        vec3 uvw = p + toLight * 0.5 * (from + to) / boxSize3;
        if (any(lessThan(uvw, vec3(0.0))) || any(greaterThan(uvw, vec3(1.0)))) break;  // left the box
        depth += max(textureLod(density, uvw, 0.0).r, 0.0) * (to - from);
        if (extinction * depth > 7.0) break;  // less than 0.1 % of the light is left
    }
    return vec4(exp(-extinction * depth), 0.0, 0.0, 0.0);
}
