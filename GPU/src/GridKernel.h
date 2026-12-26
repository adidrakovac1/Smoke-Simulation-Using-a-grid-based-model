#pragma once

#include "FieldTexture.h"
#include "smokegpu/GpuPath.h"

#include <string>

namespace smoke::gpu {

/// The cells a kernel writes, in padded coordinates: origin (0,0,0) is the corner of the ghost layer.
struct CellBox {
    int x = 0, y = 0, z = 0;
    int nx = 0, ny = 0, nz = 0;

    static CellBox interior(const FieldTexture& f) { return {1, 1, 1, f.sizeX() - 2, f.sizeY() - 2, f.sizeZ() - 2}; }
    static CellBox all(const FieldTexture& f) { return {0, 0, 0, f.sizeX(), f.sizeY(), f.sizeZ()}; }
};

/// One formula applied to every cell of a box, the GPU version of a triple loop over i, j, k (D29).
///
/// The formula is a GLSL file in GPU/shaders that defines   vec4 cellValue(ivec3 c)   and is written once;
/// it may start with lines  #include "other.glsl"  (one level). The output format decides how many of the four
/// values are kept.
/// This class puts the wrapper of the chosen path in front of it (wrap_compute.glsl or wrap_fragment.glsl).
///
/// Use:  kernel.use();  kernel.setInput("x", 0, fieldX);  kernel.set("a", 2.0f);
///       kernel.run(output, CellBox::interior(output));
/// The output must not be one of the inputs (all cells run at the same time): use two textures and swap.
///
/// run() changes OpenGL state (framebuffer, viewport, scissor, depth test, blending, culling, polygon and
/// colour mask, vertex array) and does not restore it: GpuSolver saves and restores it around its own work (GlStateGuard.h).
class GridKernel {
public:
    GridKernel() = default;
    ~GridKernel();
    GridKernel(const GridKernel&)            = delete;
    GridKernel& operator=(const GridKernel&) = delete;

    /// Reads and compiles SMOKE_GPU_SHADER_DIR/<fileName> for this path. On failure returns false and error
    /// holds the compiler or linker log; "1:LINE" in it is a line of the formula file, "0:LINE" of the wrapper,
    /// "2:LINE" and up of the included files in their order. run() accepts only outputs of this format.
    /// define: a name that is #defined in the formula, for a variant of it.
    bool load(const std::string& fileName, GpuPath path, CellFormat output, std::string& error, const char* define = nullptr);

    void use() const;
    /// Location of a uniform; throws std::runtime_error if the shader does not use one with this name.
    int  uniform(const char* name) const;
    // Values of uniforms. Call after use().
    void set(const char* name, float value) const;
    void set(const char* name, int value) const;
    void set(const char* name, bool value) const { set(name, value ? 1 : 0); }
    void setUnsigned(const char* name, unsigned value) const;
    void set3(const char* name, const float value[3]) const;
    /// count elements of a  uniform vec4 name[]  array; name must include "[0]".
    void set4Array(const char* name, int count, const float* values) const;
    /// Makes field readable in the shader as   uniform sampler3D <name>   (usampler3D for
    /// Byte). Call after use().
    void setInput(const char* name, int unit, const FieldTexture& field) const;
    /// Writes cellValue(c) into every cell c of box; other cells of output keep their value. Call after use().
    /// The formula gets the grid size from the output; pass grid when the output has another shape than the grid.
    void run(const FieldTexture& output, const CellBox& box, const GridSize* grid = nullptr) const;

private:
    void release();

    GpuPath  path_        = GpuPath::Compute;
    CellFormat output_    = CellFormat::R;
    unsigned program_     = 0;
    unsigned vertexArray_ = 0;  // fragment path only: core profile needs one bound, even without vertex data
    int      boxOrigin_   = -1;
    int      boxSize_     = -1;
    int      gridSize_    = -1;  // grid.glsl; -1 when the formula does not use it
};

} // namespace smoke::gpu
