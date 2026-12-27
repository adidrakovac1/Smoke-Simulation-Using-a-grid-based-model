#version 410 core
// Fragment path: sends the triangle of instance n to z layer boxOrigin.z + n of the output 3D texture.

layout(triangles) in;
layout(triangle_strip, max_vertices = 3) out;

uniform ivec3 boxOrigin;

flat in int instance[];
flat out int cellLayer;

void main() {
    for (int i = 0; i < 3; ++i) {
        gl_Position = gl_in[i].gl_Position;
        gl_Layer    = boxOrigin.z + instance[0];
        cellLayer   = boxOrigin.z + instance[0];
        EmitVertex();
    }
    EndPrimitive();
}
