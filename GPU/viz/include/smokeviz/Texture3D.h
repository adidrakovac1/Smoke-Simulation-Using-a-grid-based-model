#pragma once

// GPU stand-in for Integration/include/smokeviz/Texture3D.h (G4), used only by smoke_gpu_viz. The density is
// already a 3D texture on the GPU, so "uploading" only remembers which one to draw: nothing is copied.

#include <cstdint>

namespace smoke {
class GpuDensity;
}

namespace smokeviz {

class Texture3D {
public:
    void Upload(const smoke::GpuDensity& density);
    void Bind(uint32_t unit) const;
    /// The colour of the smoke (D32), when the sources have their own colours.
    void BindColour(uint32_t unit) const;
    [[nodiscard]] bool HasColour() const { return m_colour != 0; }

    [[nodiscard]] bool IsValid() const { return m_id != 0; }
    [[nodiscard]] int  Width() const { return m_nx; }
    [[nodiscard]] int  Height() const { return m_ny; }
    [[nodiscard]] int  Depth() const { return m_nz; }

private:
    uint32_t m_colour = 0;
    uint32_t m_id = 0;  // owned by the GpuSolver
    int      m_nx = 0, m_ny = 0, m_nz = 0;
};

} // namespace smokeviz
