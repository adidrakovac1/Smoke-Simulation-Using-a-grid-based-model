#include "FieldTexture.h"

#include "GridKernel.h"

#include <glad/glad.h>

#include <stdexcept>
#include <string>
#include <utility>

namespace smoke::gpu {

namespace {

struct GlFormat {
    GLint  internal;
    GLenum format, type;
};

GlFormat glFormatOf(CellFormat f) {
    switch (f) {
        case CellFormat::R:    return {GL_R32F, GL_RED, GL_FLOAT};
        case CellFormat::RG:   return {GL_RG32F, GL_RG, GL_FLOAT};
        case CellFormat::HalfR: return {GL_R16F, GL_RED, GL_FLOAT};
        case CellFormat::HalfRGBA: return {GL_RGBA16F, GL_RGBA, GL_FLOAT};
        case CellFormat::RGBA: return {GL_RGBA32F, GL_RGBA, GL_FLOAT};
        case CellFormat::Byte: break;
    }
    return {GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE};
}

} // namespace

int channelsOf(CellFormat format) {
    return format == CellFormat::RGBA || format == CellFormat::HalfRGBA ? 4 : (format == CellFormat::RG ? 2 : 1);
}

FieldTexture::~FieldTexture() { release(); }

void FieldTexture::release() {
    if (framebuffer_) glDeleteFramebuffers(1, &framebuffer_);
    if (texture_) glDeleteTextures(1, &texture_);
    framebuffer_ = texture_ = 0;
}

void FieldTexture::swap(FieldTexture& other) noexcept {
    std::swap(texture_, other.texture_);
    std::swap(framebuffer_, other.framebuffer_);
    std::swap(sx_, other.sx_);
    std::swap(sy_, other.sy_);
    std::swap(sz_, other.sz_);
    std::swap(format_, other.format_);
}

void FieldTexture::allocate(const GridSize& grid, CellFormat format) {
    if (!grid.valid()) throw std::invalid_argument("FieldTexture: invalid grid size");
    GLint limit = 0;
    glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &limit);
    // Compared without the +2, so that a huge grid size cannot overflow int.
    if (grid.nx > limit - 2 || grid.ny > limit - 2 || grid.nz > limit - 2)
        throw std::runtime_error("FieldTexture: grid too large, GL_MAX_3D_TEXTURE_SIZE = " + std::to_string(limit));
    create(grid.nx + 2, grid.ny + 2, grid.nz + 2, format, false);
}

void FieldTexture::allocateForDrawing(const GridSize& grid, CellFormat format) {
    create(grid.nx, grid.ny, grid.nz, format, true);
}

void FieldTexture::create(int sx, int sy, int sz, CellFormat format, bool linear) {
    release();
    sx_     = sx;
    sy_     = sy;
    sz_     = sz;
    format_ = format;

    const GlFormat gl     = glFormatOf(format);
    const GLint    filter = linear ? GL_LINEAR : GL_NEAREST;
    glGenTextures(1, &texture_);
    glBindTexture(GL_TEXTURE_3D, texture_);
    glTexImage3D(GL_TEXTURE_3D, 0, gl.internal, sx_, sy_, sz_, 0, gl.format, gl.type, nullptr);
    // One mip level only: otherwise the texture is incomplete.
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_3D, 0);

    if (format == CellFormat::Byte) {
        uploadBytes(std::vector<std::uint8_t>(static_cast<std::size_t>(cells()), 0));
        return;
    }
    glGenFramebuffers(1, &framebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture_, 0);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("FieldTexture: cannot render to a layered float texture (status " +
                                 std::to_string(status) + ")");
    fill(0.0f);
}

void FieldTexture::fill(float value) {
    // Clearing a layered framebuffer clears every layer. (glClearTexImage would need OpenGL 4.4.)
    const GLfloat color[4] = {value, value, value, value};
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearBufferfv(GL_COLOR, 0, color);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void FieldTexture::upload(const std::vector<float>& host) {
    if (format_ == CellFormat::Byte || static_cast<long long>(host.size()) != cells() * channelsOf(format_))
        throw std::invalid_argument("FieldTexture::upload: wrong format or number of values");
    const GlFormat gl = glFormatOf(format_);
    glBindTexture(GL_TEXTURE_3D, texture_);
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, sx_, sy_, sz_, gl.format, gl.type, host.data());
    glBindTexture(GL_TEXTURE_3D, 0);
}

void FieldTexture::uploadBytes(const std::vector<std::uint8_t>& host) { uploadBytes(host, CellBox::all(*this)); }

void FieldTexture::uploadBytes(const std::vector<std::uint8_t>& host, const CellBox& box) {
    if (format_ != CellFormat::Byte || static_cast<long long>(host.size()) != cells())
        throw std::invalid_argument("FieldTexture::uploadBytes: wrong format or number of values");
    const GlFormat gl = glFormatOf(format_);
    GLint alignment = 4;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);  // rows of bytes have no padding
    glPixelStorei(GL_UNPACK_ROW_LENGTH, sx_);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, sy_);
    const auto first = static_cast<std::size_t>(box.x) + static_cast<std::size_t>(sx_) *
                       (static_cast<std::size_t>(box.y) + static_cast<std::size_t>(sy_) * static_cast<std::size_t>(box.z));
    glBindTexture(GL_TEXTURE_3D, texture_);
    glTexSubImage3D(GL_TEXTURE_3D, 0, box.x, box.y, box.z, box.nx, box.ny, box.nz, gl.format, gl.type, host.data() + first);
    glBindTexture(GL_TEXTURE_3D, 0);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
}

void FieldTexture::download(std::vector<float>& host) const {
    if (format_ == CellFormat::Byte) throw std::invalid_argument("FieldTexture::download: float formats only");
    const GlFormat gl = glFormatOf(format_);
    host.resize(static_cast<std::size_t>(cells() * channelsOf(format_)));
    glBindTexture(GL_TEXTURE_3D, texture_);
    glGetTexImage(GL_TEXTURE_3D, 0, gl.format, gl.type, host.data());
    glBindTexture(GL_TEXTURE_3D, 0);
}

} // namespace smoke::gpu
