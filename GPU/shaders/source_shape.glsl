// Where smoke enters the box: spheres (D22, D23 soft rim), or fires (D32). Used for density and heat and for the colour.

uniform int   sourceCount;
uniform vec4  sourceSphere[8];  // centre in cell coordinates, radius in cells
uniform vec4  sourceRate[8];    // dt * densityRate, dt * temperatureRate, inner radius, 1 = has a soft rim
uniform bool  fireShape;
uniform float fireTime;         // simulated seconds: the same run always gives the same smoke

const float FIRE_HEIGHT = 0.45;  // half height of a fire in radii; kFireHeight in GpuSolver.cpp

float hash(ivec3 p) {
    uvec3 q = uvec3(p) * uvec3(1597334673u, 3812015801u, 2798796415u);
    uint  n = q.x ^ q.y ^ q.z;
    n = (n ^ (n >> 15)) * 2246822519u;
    return float((n ^ (n >> 13)) & 0xffffu) / 65535.0;
}

// Smooth noise in 0..1: random values in the corners of unit cubes, interpolated in between.
float noise(vec3 p) {
    ivec3 i = ivec3(floor(p));
    vec3  t = smoothstep(0.0, 1.0, p - vec3(i));
    vec4  a = mix(vec4(hash(i), hash(i + ivec3(0, 1, 0)), hash(i + ivec3(0, 0, 1)), hash(i + ivec3(0, 1, 1))),
                  vec4(hash(i + ivec3(1, 0, 0)), hash(i + ivec3(1, 1, 0)), hash(i + ivec3(1, 0, 1)), hash(i + ivec3(1))), t.x);
    vec2  b = mix(a.xz, a.yw, t.y);
    return mix(b.x, b.y, t.z);
}

// A fire burns low, at the bottom of the sphere, has no edge, and its outline changes all the time.
float fireWeight(int n, ivec3 c) {
    float radius = sourceSphere[n].w;
    vec3  d = (vec3(c) - sourceSphere[n].xyz) / radius;
    if (dot(d, d) > 4.0) return 0.0;
    d.y = (d.y + 1.0 - FIRE_HEIGHT) / FIRE_HEIGHT;
    vec3  at = vec3(d.x, 0.5 * d.y, d.z) * 2.5 + vec3(17.0 * float(n), -2.0 * fireTime, 0.7 * fireTime);
    float ragged = 0.65 * noise(at) + 0.35 * noise(2.3 * at);
    float q = length(d) + 1.1 * (ragged - 0.5);
    float w = 1.0 - smoothstep(0.0, 1.0, q);
    return w * w;  // most of it in the middle, where the smoke rises; the outer part only feathers the base
}

// How much of source n reaches cell c, 0 to 1.
float sourceWeight(int n, ivec3 c) {
    if (fireShape) return fireWeight(n, c);
    precise vec3  d  = vec3(c) - sourceSphere[n].xyz;
    precise float d2 = d.x * d.x + d.y * d.y + d.z * d.z;  // precise: the same cells as on the CPU
    float radius = sourceSphere[n].w, inner = sourceRate[n].z;
    if (d2 > radius * radius) return 0.0;
    if (sourceRate[n].w > 0.0 && d2 > inner * inner) {
        float t = (radius - sqrt(d2)) / (radius - inner);
        return t * t * (3.0 - 2.0 * t);
    }
    return 1.0;
}
