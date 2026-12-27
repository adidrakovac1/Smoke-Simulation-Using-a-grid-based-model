#pragma once

#include <glad/glad.h>

namespace smoke::gpu {

/// Saves the OpenGL state that FieldTexture and GridKernel change and puts it back at the end of the scope, so a
/// program that also draws (the Renderer, G4) does not notice that the solver ran in between.
/// The bindings of GL_TEXTURE_3D are not kept: whoever draws a 3D texture binds it itself.
class GlStateGuard {
public:
    GlStateGuard() {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer_);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer_);
        glGetIntegerv(GL_VIEWPORT, viewport_);
        glGetIntegerv(GL_SCISSOR_BOX, scissor_);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program_);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertexArray_);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture_);
        glGetIntegerv(GL_POLYGON_MODE, polygonMode_);
        glGetBooleanv(GL_COLOR_WRITEMASK, colorMask_);
        for (int n = 0; n < kCaps; ++n) enabled_[n] = glIsEnabled(kCap[n]);
    }
    ~GlStateGuard() {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(drawFramebuffer_));
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(readFramebuffer_));
        glViewport(viewport_[0], viewport_[1], viewport_[2], viewport_[3]);
        glScissor(scissor_[0], scissor_[1], scissor_[2], scissor_[3]);
        // A program that was deleted while it was in use is gone once another one is used: then there is none to restore.
        const auto program = static_cast<GLuint>(program_);
        glUseProgram(program != 0 && glIsProgram(program) == GL_TRUE ? program : 0);
        glBindVertexArray(static_cast<GLuint>(vertexArray_));
        glActiveTexture(static_cast<GLenum>(activeTexture_));
        glPolygonMode(GL_FRONT_AND_BACK, static_cast<GLenum>(polygonMode_[0]));
        glColorMask(colorMask_[0], colorMask_[1], colorMask_[2], colorMask_[3]);
        for (int n = 0; n < kCaps; ++n) enabled_[n] ? glEnable(kCap[n]) : glDisable(kCap[n]);
    }
    GlStateGuard(const GlStateGuard&)            = delete;
    GlStateGuard& operator=(const GlStateGuard&) = delete;

private:
    static constexpr int    kCaps = 4;
    static constexpr GLenum kCap[kCaps] = {GL_SCISSOR_TEST, GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE};

    GLint     drawFramebuffer_ = 0, readFramebuffer_ = 0, program_ = 0, vertexArray_ = 0, activeTexture_ = 0;
    GLint     viewport_[4] = {}, scissor_[4] = {}, polygonMode_[2] = {};
    GLboolean colorMask_[4] = {}, enabled_[kCaps] = {};
};

} // namespace smoke::gpu
