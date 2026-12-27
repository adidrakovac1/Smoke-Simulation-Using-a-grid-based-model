// The value of the same cell of another texture, ghost layer included: brings a small box that was written to the second
// copy of a field back to the first one (GpuSolver::setObstacles).
uniform sampler3D source;

vec4 cellValue(ivec3 c) { return texelFetch(source, c, 0); }
