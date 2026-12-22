#pragma once

#include <string>

struct GLFWwindow;

namespace smoke::gpu {

/// What the OpenGL driver reported for the context that was created.
struct GlInfo {
    int         major = 0;
    int         minor = 0;
    std::string vendor;
    std::string renderer;
    std::string version;
    bool        compute = false;  ///< OpenGL >= 4.3: compute shaders and shader storage buffers available
};

/// An OpenGL context without a visible window, for programs that only compute (checks, tests, benchmarks).
/// The visualization (later, G4 in GPU/README.md) uses the Renderer's window and context instead.
///
/// create() first asks for OpenGL 4.6 down to 4.3 (compute shaders). If none of these exists (macOS stops at
/// 4.1), it still opens the highest older version, only to report it in info(); compute is then false.
class GpuContext {
public:
    GpuContext() = default;
    ~GpuContext();
    GpuContext(const GpuContext&)            = delete;
    GpuContext& operator=(const GpuContext&) = delete;

    /// Creates the context and makes it current on this thread. Returns false if no OpenGL context at all
    /// could be created (error explains why). A true result with info().compute == false means "OpenGL works,
    /// but without compute shaders".
    bool create(std::string& error);

    const GlInfo& info() const { return info_; }

private:
    GLFWwindow* window_      = nullptr;
    bool        glfwStarted_ = false;
    GlInfo      info_;
};

} // namespace smoke::gpu
