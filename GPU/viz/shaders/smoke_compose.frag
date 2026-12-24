// No #version line: the Renderer's ShaderProgram adds it (GLSL 3.30 to 4.10, from the OpenGL context).

// Puts the smoke that was drawn at half the resolution over the scene (D34). "Joint bilateral upsampling" (Kopf et al.
// 2007): of the four smoke pixels around this one, those whose ray ended at the same distance as here count most.
// Plain bilinear filtering would mix the smoke in front of a table with the smoke in front of the wall behind it, and
// leave a pale or dark rim around the table.
in vec2 v_Ndc;
out vec4 FragColor;

uniform sampler2D u_Smoke;          // colour * opacity, opacity
uniform sampler2D u_SmokeDistance;  // how far the scene is along the ray of that pixel
uniform sampler2D u_SceneDepth;
uniform bool u_UseSceneDepth;
uniform mat4 u_InvViewProj;
uniform vec3 u_CameraPos;

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy), last = textureSize(u_Smoke, 0) - 1;
    float here = 1.0e4;  // nothing drawn: the same value as in smoke_volume.frag
    if (u_UseSceneDepth) {
        float depth = texelFetch(u_SceneDepth, pixel, 0).r;
        if (depth < 1.0) {
            vec4 p = u_InvViewProj * vec4(v_Ndc, depth * 2.0 - 1.0, 1.0);
            here = distance(p.xyz / p.w, u_CameraPos);
        }
    }
    vec2  at = 0.5 * gl_FragCoord.xy - 0.5, part = fract(at);
    ivec2 first = ivec2(floor(at));
    vec4  sum = vec4(0.0);
    float weights = 0.0;
    for (int n = 0; n < 4; ++n) {
        ivec2 o = ivec2(n & 1, n >> 1), q = clamp(first + o, ivec2(0), last);
        float bilinear = (o.x == 1 ? part.x : 1.0 - part.x) * (o.y == 1 ? part.y : 1.0 - part.y);
        float gap = abs(texelFetch(u_SmokeDistance, q, 0).r - here) / here;
        float w = bilinear / (1.0e-4 + gap * gap);  // a gap of 1 % of the distance halves the weight
        sum += w * texelFetch(u_Smoke, q, 0);
        weights += w;
    }
    FragColor = sum / weights;
}
