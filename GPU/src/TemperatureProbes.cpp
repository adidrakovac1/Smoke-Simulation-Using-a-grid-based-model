#include "TemperatureProbes.h"

#include "FieldTexture.h"

#include <glad/glad.h>

namespace smoke::gpu {

namespace {
int sectionCells(const DuctAir& d) { return (d.last[1] - d.first[1] + 1) * (d.last[2] - d.first[2] + 1); }
}

TemperatureProbes::~TemperatureProbes() {
    forget();
    if (framebuffer_) glDeleteFramebuffers(1, &framebuffer_);
    if (buffer_) glDeleteBuffers(1, &buffer_);
}

void TemperatureProbes::set(const std::vector<std::array<int, 3>>& cells) {
    if (cells == cells_) return;
    forget();
    cells_ = cells;
}

void TemperatureProbes::forget() {
    if (fence_) glDeleteSync(static_cast<GLsync>(fence_));
    fence_ = nullptr;
    values_.clear();
    flows_.clear();
    steps_ = 0;
}

void TemperatureProbes::update(const FieldTexture& scalars, const FieldTexture& velocity, const std::vector<DuctAir>& ducts) {
    if (ducts.size() != flows_.size()) flows_.clear();
    if (cells_.empty() && ducts.empty()) return;
    GLint packBuffer = 0;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packBuffer);
    const std::size_t probeFloats = cells_.size() * 2;  // density and temperature
    if (fence_) {
        const GLenum state = glClientWaitSync(static_cast<GLsync>(fence_), 0, 0);  // 0 ns: only asks
        if (state == GL_ALREADY_SIGNALED || state == GL_CONDITION_SATISFIED) {
            glDeleteSync(static_cast<GLsync>(fence_));
            fence_ = nullptr;
            std::size_t count = probeFloats;
            for (const DuctAir& d : asked_) count += static_cast<std::size_t>(2 * sectionCells(d));
            std::vector<float> both(count);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer_);
            glGetBufferSubData(GL_PIXEL_PACK_BUFFER, 0, static_cast<GLsizeiptr>(count * sizeof(float)), both.data());
            values_.resize(cells_.size());
            for (std::size_t n = 0; n < cells_.size(); ++n) values_[n] = both[2 * n + 1];
            flows_.clear();
            std::size_t at = probeFloats;
            for (std::size_t n = 0; asked_.size() == ducts.size() && n < asked_.size(); ++n) {
                float     sum   = 0.0f;  // cells/s on both sides of the faces of the section
                const int cells = 2 * sectionCells(asked_[n]);
                for (int c = 0; c < cells; ++c) sum += both[at++];
                const float h = asked_[n].cellSize;
                flows_.push_back(0.5f * sum * h * h * h);  // the mean of the two, in m/s, times the face
            }
        }
    }
    if (steps_++ % kEvery == 0 && !fence_) {
        if (!framebuffer_) glGenFramebuffers(1, &framebuffer_);
        if (!buffer_) glGenBuffers(1, &buffer_);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer_);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer_);
        asked_ = ducts;
        std::size_t count = probeFloats;
        for (const DuctAir& d : asked_) count += static_cast<std::size_t>(2 * sectionCells(d));
        glBufferData(GL_PIXEL_PACK_BUFFER, static_cast<GLsizeiptr>(count * sizeof(float)), nullptr, GL_STREAM_READ);
        for (std::size_t n = 0; n < cells_.size(); ++n) {
            const auto& [i, j, k] = cells_[n];
            glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, scalars.id(), 0, k);
            glReadPixels(i, j, 1, 1, GL_RG, GL_FLOAT, reinterpret_cast<void*>(n * 2 * sizeof(float)));  // an offset in the buffer
        }
        std::size_t at = probeFloats;
        for (const DuctAir& d : asked_)
            for (int k = d.first[2]; k <= d.last[2]; ++k) {
                const int rows = d.last[1] - d.first[1] + 1;
                glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, velocity.id(), 0, k);
                glReadPixels(d.flowAt, d.first[1], 2, rows, GL_RED, GL_FLOAT, reinterpret_cast<void*>(at * sizeof(float)));
                at += static_cast<std::size_t>(2 * rows);
            }
        // The texture must not stay attached: the next pass writes it.
        glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, 0, 0, 0);
        fence_ = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        glFlush();  // or the fence may never be sent
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(packBuffer));
}

} // namespace smoke::gpu
