// Check of both paths (smoke_gpu_check): a * x(c) + a different weight for each of the six neighbours in y.
// The weights differ, so a swapped axis or a layer shifted by one gives a wrong result.

uniform sampler3D x;
uniform sampler3D y;
uniform float     a;

vec4 cellValue(ivec3 c) {
    float r = a * texelFetch(x, c, 0).r
         +  1.0 * texelFetch(y, c - ivec3(1, 0, 0), 0).r +  2.0 * texelFetch(y, c + ivec3(1, 0, 0), 0).r
         +  4.0 * texelFetch(y, c - ivec3(0, 1, 0), 0).r +  8.0 * texelFetch(y, c + ivec3(0, 1, 0), 0).r
         + 16.0 * texelFetch(y, c - ivec3(0, 0, 1), 0).r + 32.0 * texelFetch(y, c + ivec3(0, 0, 1), 0).r;
    return vec4(r, 0.0, 0.0, 0.0);
}
