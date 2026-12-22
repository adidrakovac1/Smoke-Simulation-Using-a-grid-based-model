#pragma once

#include <string>

namespace smoke::gpu {

/// One compute shader, compiled and linked into its own OpenGL program.
/// Needs a current OpenGL 4.3+ context (GpuContext or the Renderer's window).
class ComputeProgram {
public:
    ComputeProgram() = default;
    ~ComputeProgram();
    ComputeProgram(const ComputeProgram&)            = delete;
    ComputeProgram& operator=(const ComputeProgram&) = delete;
    ComputeProgram(ComputeProgram&& other) noexcept;
    ComputeProgram& operator=(ComputeProgram&& other) noexcept;

    /// Reads SMOKE_GPU_SHADER_DIR/<fileName>, compiles and links it. On failure returns false and error holds
    /// the compiler or linker log.
    bool load(const std::string& fileName, std::string& error);

    unsigned id() const { return program_; }
    void     use() const;

    /// glDispatchCompute with enough groups to cover count items, groupSize items per group (1D).
    static void dispatch1D(unsigned count, unsigned groupSize);

private:
    unsigned program_ = 0;
};

} // namespace smoke::gpu
