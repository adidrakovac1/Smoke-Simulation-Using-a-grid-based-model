#pragma once

namespace smoke::gpu {

/// How the shaders are started (decision D29). The formula of a stage is the same GLSL file in both cases.
///   Compute    OpenGL 4.3+: a compute shader writes the output texture with imageStore (Windows, Linux).
///   Fragment   OpenGL 4.1+: the output 3D texture is a render target; one triangle per z layer covers the
///              cells and the fragment shader returns the new value of its cell (macOS stops at 4.1).
enum class GpuPath { Compute, Fragment };

inline const char* pathName(GpuPath path) { return path == GpuPath::Compute ? "compute" : "fragment"; }

/// Can the current OpenGL context run this path?
bool pathSupported(GpuPath path);

/// Compute if the current context has it, otherwise Fragment.
GpuPath bestPath();

} // namespace smoke::gpu
