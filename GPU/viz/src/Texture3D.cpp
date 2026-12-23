#include "smokeviz/Texture3D.h"

#include "smoke/SmokeSolver.h"

#include <glad/glad.h>

namespace smokeviz {

void Texture3D::Upload(const smoke::GpuDensity& density) {
    const smoke::GridSize g = density.size();
    m_id = density.texture();
    m_nx = g.nx;
    m_ny = g.ny;
    m_nz = g.nz;
}

void Texture3D::Bind(uint32_t unit) const {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_3D, m_id);
}

} // namespace smokeviz
