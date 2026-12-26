#version 430 core
// Compute path (D29, Windows/Linux): GridKernel puts this in front of a formula file that defines cellValue().
// OUTPUT_FORMAT is replaced by GridKernel with the format of the output texture (r32f, rg32f, rgba32f, r16f or rgba16f).

layout(local_size_x = 4, local_size_y = 4, local_size_z = 4) in;  // kGroupSize in GridKernel.cpp
layout(OUTPUT_FORMAT, binding = 0) writeonly uniform image3D outputField;

uniform ivec3 boxOrigin;
uniform ivec3 boxSize;

vec4 cellValue(ivec3 c);

void main() {
    ivec3 local = ivec3(gl_GlobalInvocationID);
    if (any(greaterThanEqual(local, boxSize))) return;  // the last group may reach past the box
    ivec3 c = boxOrigin + local;
    imageStore(outputField, c, cellValue(c));
}
