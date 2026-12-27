// No #version line: the Renderer's ShaderProgram adds it (GLSL 3.30 to 4.10, from the OpenGL context).

// GPU version of Integration/shaders/volume_raymarch.frag (D32): the same, except that the smoke may have its own colour
// in every place (u_Tint, smokeColourAt), that the steps towards the light grow with the distance (lightReaching), and
// the two faster ways of D34: the light may be read from a 3D texture (u_Light, GPU/shaders/smoke_light.glsl), and the
// picture may be half as wide and high as the scene (u_HalfSize, put together by smoke_compose.frag).
//
// Volume ray marching of the smoke density (Crane, Llamas, Tariq: "Real-Time Simulation and Rendering of 3D
// Fluids", GPU Gems 3, chapter 30, section 30.3).
//
// For this pixel:
//   1. build the view ray (camera position, direction through the pixel),
//   2. find where the ray enters and leaves the box (t0, t1),
//   3. walk from t0 to t1 in u_Steps equal steps; at each sample read the density rho and
//        opacity of the step   a = 1 - exp(-u_Absorption * rho * ds)        (Beer-Lambert law)
//        colour  += T * a * (smoke colour * light reaching the sample)
//        T       *= 1 - a                                                    (T = transmittance so far)
//   4. output colour and opacity 1 - T; OpenGL blends it over the background.

in vec2 v_Ndc;
layout(location = 0) out vec4 FragColor;
layout(location = 1) out float SceneDistance;  // only kept in the picture of half size

uniform sampler3D u_Density;
uniform sampler3D u_Tint;      // rgb = colour * amount, a = amount (GpuSolver::colourTexture)
uniform bool  u_UseTint;
uniform mat4  u_InvViewProj;   // clip space -> world space
uniform vec3  u_CameraPos;
uniform vec3  u_BoxMin;        // world-space box that the grid fills
uniform vec3  u_BoxSize;
uniform int   u_Steps;
uniform int   u_LightSteps;    // 0 = no self-shadowing
uniform float u_Absorption;
uniform float u_ShadowStrength;
uniform float u_Ambient;
uniform vec3  u_SmokeColor;
uniform vec3  u_ToLight;       // unit vector towards the light
uniform vec3  u_LightColor;
uniform float u_Jitter;        // 1 = shift the first sample per pixel
uniform sampler2D u_SceneDepth;   // depth of the opaque scene (decision D13)
uniform bool  u_UseSceneDepth;
uniform sampler3D u_Light;     // share of the light that reaches every cell
uniform bool  u_UseLight;
uniform bool  u_HalfSize;
uniform float u_ClipTop;       // smoke above this height is not drawn

const int MAX_STEPS = 512;
const int MAX_LIGHT_STEPS = 32;

// World position -> texture coordinates in [0,1]^3. Texel centres are cell centres, and the box faces are the
// walls of the simulation, so no extra offset is needed.
vec3 toBox(vec3 world) { return (world - u_BoxMin) / u_BoxSize; }

float densityAt(vec3 uvw) { return max(texture(u_Density, uvw).r, 0.0); }

// The part of the smoke that came from coloured sources has their colour, the rest the colour of the panel.
vec3 smokeColourAt(vec3 uvw, float rho)
{
    if (!u_UseTint) return u_SmokeColor;
    vec4 tint = max(texture(u_Tint, uvw), vec4(0.0));
    return (tint.rgb + max(rho - tint.a, 0.0) * u_SmokeColor) / max(rho, tint.a);
}

// Ray / axis-aligned box intersection ("slab" method): the ray is inside the box where it is between the two
// planes of every axis at the same time.
bool intersectBox(vec3 ro, vec3 rd, out float t0, out float t1)
{
    vec3 inv = 1.0 / rd;
    vec3 a = (u_BoxMin - ro) * inv;
    vec3 top = u_BoxMin + u_BoxSize;
    top.y = min(top.y, u_ClipTop);
    vec3 b = (top - ro) * inv;
    vec3 tMin = min(a, b);
    vec3 tMax = max(a, b);
    t0 = max(max(tMin.x, tMin.y), tMin.z);
    t1 = min(min(tMax.x, tMax.y), tMax.z);
    t0 = max(t0, 0.0);              // the camera may be inside the box
    return t1 > t0;
}

// How much light reaches point p: march towards the light and add up the density on the way. The steps start short and
// grow, step j ends at reach * ((j + 1) / n)^2. With equal steps the first one was 2 m long in the building, so it
// jumped over the smoke next to p and left bright patches with sharp edges on the plume.
float lightReaching(vec3 p)
{
    if (u_LightSteps <= 0) return 1.0;
    float reach = 0.5 * length(u_BoxSize);
    float opticalDepth = 0.0;
    for (int j = 0; j < MAX_LIGHT_STEPS; ++j) {
        if (j >= u_LightSteps) break;
        float from = float(j) / float(u_LightSteps), to = float(j + 1) / float(u_LightSteps);
        from *= from * reach;
        to   *= to * reach;
        vec3 uvw = toBox(p + u_ToLight * 0.5 * (from + to));
        if (any(lessThan(uvw, vec3(0.0))) || any(greaterThan(uvw, vec3(1.0)))) break;  // left the box
        opticalDepth += densityAt(uvw) * (to - from);
        if (u_Absorption * u_ShadowStrength * opticalDepth > 7.0) break;  // less than 0.1 % of the light is left
    }
    return exp(-u_Absorption * u_ShadowStrength * opticalDepth);
}

// Depth of the opaque scene for this pixel. A pixel of half size covers four of the scene: the nearest and the farthest
// of them are taken in turns, like the squares of a chessboard, so that at an edge smoke_compose.frag finds both.
float sceneDepth()
{
    if (!u_HalfSize) return texture(u_SceneDepth, gl_FragCoord.xy / vec2(textureSize(u_SceneDepth, 0))).r;
    ivec2 p = ivec2(gl_FragCoord.xy), q = 2 * p, last = textureSize(u_SceneDepth, 0) - 1;
    float a = texelFetch(u_SceneDepth, min(q, last), 0).r, b = texelFetch(u_SceneDepth, min(q + ivec2(1, 0), last), 0).r;
    float c = texelFetch(u_SceneDepth, min(q + ivec2(0, 1), last), 0).r, d = texelFetch(u_SceneDepth, min(q + ivec2(1, 1), last), 0).r;
    return ((p.x + p.y) & 1) == 0 ? min(min(a, b), min(c, d)) : max(max(a, b), max(c, d));
}

void main()
{
    FragColor = vec4(0.0);
    SceneDistance = 1.0e4;
    vec4 farPoint = u_InvViewProj * vec4(v_Ndc, 1.0, 1.0);
    vec3 rd = normalize(farPoint.xyz / farPoint.w - u_CameraPos);
    vec3 ro = u_CameraPos;

    float t0, t1;
    // No discard: in the picture of half size SceneDistance must be written for every pixel.
    bool inBox = intersectBox(ro, rd, t0, t1);

    // Opaque objects hide the smoke behind them: read the depth the Renderer wrote for this pixel, turn it back
    // into a world position and cut the ray there. Depth 1.0 means "nothing was drawn here".
    if (u_UseSceneDepth) {
        float depth = sceneDepth();
        if (depth < 1.0) {
            vec4 scenePoint = u_InvViewProj * vec4(v_Ndc, depth * 2.0 - 1.0, 1.0);
            SceneDistance = dot(scenePoint.xyz / scenePoint.w - ro, rd);
            t1 = min(t1, SceneDistance);
        }
    }
    if (!inBox || t1 <= t0) return;  // beside the box, or an object is in front of it

    float ds = (t1 - t0) / float(u_Steps);
    // A different sub-step offset for neighbouring pixels turns visible "rings" into fine noise.
    float offset = 0.5;
    if (u_Jitter > 0.5)
        offset = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));

    float transmittance = 1.0;
    vec3 colour = vec3(0.0);
    for (int i = 0; i < MAX_STEPS; ++i) {
        if (i >= u_Steps) break;
        vec3 p = ro + rd * (t0 + (float(i) + offset) * ds);
        vec3 uvw = toBox(p);
        float rho = densityAt(uvw);
        if (rho > 1e-4) {
            float a = 1.0 - exp(-u_Absorption * rho * ds);
            vec3 radiance = smokeColourAt(uvw, rho) * (vec3(u_Ambient) + u_LightColor * (u_UseLight ? texture(u_Light, uvw).r : lightReaching(p)));
            colour += transmittance * a * radiance;
            transmittance *= 1.0 - a;
            if (transmittance < 0.01) break;   // nothing behind this point is visible any more
        }
    }

    FragColor = vec4(colour, 1.0 - transmittance);
}
