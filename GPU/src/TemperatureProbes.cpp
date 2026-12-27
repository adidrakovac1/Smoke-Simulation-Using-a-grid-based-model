#include "TemperatureProbes.h"

#include "FieldTexture.h"

#include <glad/glad.h>

namespace smoke::gpu {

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
    steps_ = 0;
}

void TemperatureProbes::update(const FieldTexture& scalars) {
    if (cells_.empty()) return;
    GLint packBuffer = 0;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packBuffer);
    const auto bytes = static_cast<GLsizeiptr>(cells_.size() * 2 * sizeof(float));  // density and temperature
    if (fence_) {
        const GLenum state = glClientWaitSync(static_cast<GLsync>(fence_), 0, 0);  // 0 ns: only asks
        if (state == GL_ALREADY_SIGNALED || state == GL_CONDITION_SATISFIED) {
            glDeleteSync(static_cast<GLsync>(fence_));
            fence_ = nullptr;
            std::vector<float> both(cells_.size() * 2);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer_);
            glGetBufferSubData(GL_PIXEL_PACK_BUFFER, 0, bytes, both.data());
            values_.resize(cells_.size());
            for (std::size_t n = 0; n < cells_.size(); ++n) values_[n] = both[2 * n + 1];
        }
    }
    if (steps_++ % kEvery == 0 && !fence_) {
        if (!framebuffer_) glGenFramebuffers(1, &framebuffer_);
        if (!buffer_) glGenBuffers(1, &buffer_);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer_);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer_);
        glBufferData(GL_PIXEL_PACK_BUFFER, bytes, nullptr, GL_STREAM_READ);
        for (std::size_t n = 0; n < cells_.size(); ++n) {
            const auto& [i, j, k] = cells_[n];
            glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, scalars.id(), 0, k);
            glReadPixels(i, j, 1, 1, GL_RG, GL_FLOAT, reinterpret_cast<void*>(n * 2 * sizeof(float)));  // an offset in the buffer
        }
        // The texture must not stay attached: the next pass writes it.
        glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, 0, 0, 0);
        fence_ = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        glFlush();  // or the fence may never be sent
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(packBuffer));
}

} // namespace smoke::gpu
