#include "grid.glsl"
#include "curl.glsl"
// Stage 2b: |curl u|, needed at the neighbours by confinement.glsl.
uniform sampler3D velocity;

#ifdef NOTHING  // written over the ducts, GpuSolver::ducts(): with |curl u| even there, confinement has no direction and no force
vec4 cellValue(ivec3 c) { return vec4(0.0); }
#else
vec4 cellValue(ivec3 ghost) { return vec4(length(curl(velocity, nearestInterior(ghost))), 0.0, 0.0, 0.0); }
#endif
