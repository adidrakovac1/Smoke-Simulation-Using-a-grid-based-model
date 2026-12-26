#version 410 core
// Fragment path (D29, macOS): GridKernel puts this in front of a formula file that defines cellValue().
// One pixel of layer cellLayer is one cell. (gl_Layer cannot be read here before GLSL 4.30.)

flat in int cellLayer;
layout(location = 0) out vec4 outputValue;

vec4 cellValue(ivec3 c);

void main() {
    outputValue = cellValue(ivec3(ivec2(gl_FragCoord.xy), cellLayer));
}
