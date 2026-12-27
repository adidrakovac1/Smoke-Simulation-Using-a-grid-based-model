#version 410 core
// Fragment path: one triangle that covers the whole layer, without vertex data. One instance per z layer.

flat out int instance;

void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);  // (0,0), (2,0), (0,2)
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
    instance = gl_InstanceID;
}
