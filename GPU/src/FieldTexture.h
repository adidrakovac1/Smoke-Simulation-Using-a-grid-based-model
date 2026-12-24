#pragma once

#include "smoke/GridSize.h"

#include <cstdint>
#include <vector>

namespace smoke::gpu {

struct CellBox;  // GridKernel.h

/// What one cell of a texture holds. The simulation fields are 32-bit floats, as on the CPU.
///   R    one value (pressure, divergence, |vorticity|, density for drawing)
///   RG   density and temperature
///   RGBA velocity u, v, w (a is unused: three-channel textures cannot be written by shaders); colour of the smoke
///   HalfR, HalfRGBA one and four values in 16-bit floats: only for drawing, where the GPU filters it much faster
///   Byte one unsigned byte (cell types); read-only for the shaders (usampler3D)
enum class CellFormat { R, RG, RGBA, HalfR, HalfRGBA, Byte };

/// Values per cell in host memory.
int channelsOf(CellFormat format);

/// One 3D texture on the GPU, one texel per cell. A simulation field has the ghost layer: texel (i, j, k) is the
/// padded cell (i, j, k) of the CPU solver, the interior is 1..nx, 1..ny, 1..nz.
/// Works on both paths (D29): shaders read it with texelFetch; it is written with imageStore (compute) or
/// through its layered framebuffer (fragment). Needs a current OpenGL 4.1+ context.
class FieldTexture {
public:
    FieldTexture() = default;
    ~FieldTexture();
    FieldTexture(const FieldTexture&)            = delete;
    FieldTexture& operator=(const FieldTexture&) = delete;

    /// (Re)allocates the texture for this grid plus its ghost layer and sets everything to zero. Throws
    /// std::runtime_error if the driver cannot hold or render to such a texture.
    void allocate(const GridSize& grid, CellFormat format = CellFormat::R);
    /// The same without a ghost layer and with linear filtering, for drawing.
    void allocateForDrawing(const GridSize& grid, CellFormat format = CellFormat::R);

    /// Sets every channel of every cell, the ghost layer included. Not for Byte.
    void fill(float value);

    /// Copies between host memory and the GPU: cells() * channels values, i fastest. Slow: for tests, set-up and
    /// numbers on demand, not for the simulation step.
    void upload(const std::vector<float>& host);
    void uploadBytes(const std::vector<std::uint8_t>& host);  // Byte only
    /// Only the cells of the box; host still has the values of the whole texture.
    void uploadBytes(const std::vector<std::uint8_t>& host, const CellBox& box);
    void download(std::vector<float>& host) const;

    void swap(FieldTexture& other) noexcept;

    int        sizeX() const { return sx_; }
    int        sizeY() const { return sy_; }
    int        sizeZ() const { return sz_; }
    long long  cells() const { return 1LL * sx_ * sy_ * sz_; }
    CellFormat format() const { return format_; }

    unsigned id() const { return texture_; }
    unsigned framebuffer() const { return framebuffer_; }

private:
    void create(int sx, int sy, int sz, CellFormat format, bool linear);
    void release();

    unsigned   texture_     = 0;
    unsigned   framebuffer_ = 0;  // all z layers attached at once; 0 for Byte
    int        sx_ = 0, sy_ = 0, sz_ = 0;
    CellFormat format_ = CellFormat::R;
};

} // namespace smoke::gpu
