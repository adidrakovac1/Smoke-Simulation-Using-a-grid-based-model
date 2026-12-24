// GPU version of Integration/src/VolumeRaymarchPass.cpp. New: the smoke has its own colour in every place (D32), and two
// faster ways to draw it (D34), both chosen in smoke::SmokeDrawing:
//   light once per cell   every sample of a view ray used to walk towards the light by itself, although neighbouring
//                         pixels get almost the same answer. Now one pass computes it for every cell and drawing reads it.
//   half size             the smoke is drawn into its own picture with a quarter of the pixels and then put over the
//                         scene (smoke_compose.frag). Smoke is soft, so little is lost; the scene keeps its resolution.
#include "smokeviz/VolumeRaymarchPass.h"

#include "FieldTexture.h"
#include "GlStateGuard.h"
#include "GridKernel.h"
#include "smoke/SmokeSolver.h"
#include "smokeviz/Texture3D.h"

#include "core/Camera.h"
#include "core/ShaderProgram.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_inverse.hpp>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <stdexcept>

namespace smokeviz {

VolumeRaymarchPass::VolumeRaymarchPass() = default;

VolumeRaymarchPass::~VolumeRaymarchPass() {
    if (m_vao != 0) glDeleteVertexArrays(1, &m_vao);
    if (m_half.framebuffer != 0) glDeleteFramebuffers(1, &m_half.framebuffer);
    const GLuint textures[] = {m_half.smoke, m_half.distance};
    glDeleteTextures(2, textures);  // 0 is ignored
}

bool VolumeRaymarchPass::Init(const std::string&) {  // not the folder of Integration/
    const std::string dir = SMOKE_GPU_VIZ_SHADER_DIR;
    m_shader = std::make_unique<ShaderProgram>(dir + "/smoke_volume.vert", dir + "/smoke_volume.frag");
    m_compose = std::make_unique<ShaderProgram>(dir + "/smoke_volume.vert", dir + "/smoke_compose.frag");
    if (m_vao == 0) glGenVertexArrays(1, &m_vao);
    m_light       = std::make_unique<smoke::gpu::FieldTexture>();
    m_lightKernel = std::make_unique<smoke::gpu::GridKernel>();
    std::string error;
    if (!m_lightKernel->load("smoke_light.glsl", smoke::gpu::bestPath(), smoke::gpu::CellFormat::HalfR, error)) {
        spdlog::error("[VolumeRaymarchPass] {}", error);
        return false;
    }
    return m_shader->IsValid() && m_compose->IsValid();
}

void VolumeRaymarchPass::ComputeLight(const Texture3D& density, const glm::vec3& boxSize, const VolumeSettings& settings,
                                      const glm::vec3& toLight, int coarser) const {
    const smoke::gpu::GlStateGuard guard;
    const smoke::GridSize g{(density.Width() + coarser - 1) / coarser, (density.Height() + coarser - 1) / coarser,
                            (density.Depth() + coarser - 1) / coarser};
    if (m_light->sizeX() != g.nx || m_light->sizeY() != g.ny || m_light->sizeZ() != g.nz)
        m_light->allocateForDrawing(g, smoke::gpu::CellFormat::HalfR);
    const glm::vec3 cells{g.nx, g.ny, g.nz}, direction = glm::normalize(toLight);
    m_lightKernel->use();
    density.Bind(0);
    m_lightKernel->set("density", 0);
    m_lightKernel->set3("gridCells", &cells.x);
    m_lightKernel->set3("boxSize3", &boxSize.x);
    m_lightKernel->set3("toLight", &direction.x);
    m_lightKernel->set("extinction", settings.absorption * settings.shadowStrength);
    m_lightKernel->set("lightSteps", std::clamp(settings.lightSteps, 1, 32));
    m_lightKernel->run(*m_light, smoke::gpu::CellBox::all(*m_light));
}

void VolumeRaymarchPass::PrepareHalfSize(int width, int height) const {
    if (m_half.framebuffer != 0 && m_half.width == width && m_half.height == height) return;
    if (m_half.framebuffer == 0) {
        glGenFramebuffers(1, &m_half.framebuffer);
        glGenTextures(1, &m_half.smoke);
        glGenTextures(1, &m_half.distance);
    }
    m_half.width  = width;
    m_half.height = height;
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_FRAMEBUFFER, m_half.framebuffer);
    const auto attach = [&](GLuint texture, GLenum attachment, GLint format, GLenum channels) {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, channels, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, GL_TEXTURE_2D, texture, 0);
    };
    attach(m_half.smoke, GL_COLOR_ATTACHMENT0, GL_RGBA16F, GL_RGBA);
    attach(m_half.distance, GL_COLOR_ATTACHMENT1, GL_R32F, GL_RED);
    glBindTexture(GL_TEXTURE_2D, 0);
    const GLenum buffers[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, buffers);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("VolumeRaymarchPass: the framebuffer of half size is not complete");
}

void VolumeRaymarchPass::Draw(const Camera& camera, const Texture3D& density, const glm::vec3& boxMin,
                              const glm::vec3& boxSize, const VolumeSettings& settings, const glm::vec3& toLight,
                              const glm::vec3& lightColor) const {
    if (!m_shader || !m_shader->IsValid() || !density.IsValid()) return;

    const smoke::SmokeDrawing how = smoke::gpuSceneSettings().drawing;
    const bool useLight = how.lightCells > 0 && settings.lightSteps > 0;  // 0 steps: no shadows, nothing to compute
    if (useLight) ComputeLight(density, boxSize, settings, toLight, how.lightCells);

    // The smoke is transparent: it must not write depth, and it is blended over the opaque scene.
    // The fixed depth test is off; instead the shader reads the scene depth and stops each ray there, so
    // objects in front of or inside the smoke hide the right part of it (decision D13).
    const GLboolean hadCull = glIsEnabled(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    how.halfSize ? glDisable(GL_BLEND) : glEnable(GL_BLEND);  // half size: blended when it is put over the scene
    // The shader outputs colour already multiplied by its opacity ("premultiplied alpha"):
    // result = smoke + background * (1 - opacity).
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    m_shader->Bind();
    m_shader->SetUniform("u_Density", 0);
    m_shader->SetUniform("u_InvViewProj", glm::inverse(camera.GetViewProjection()));
    m_shader->SetUniform("u_CameraPos", camera.GetPosition());
    m_shader->SetUniform("u_BoxMin", boxMin);
    m_shader->SetUniform("u_BoxSize", boxSize);
    m_shader->SetUniform("u_ClipTop", how.clipTop);
    m_shader->SetUniform("u_Steps", std::clamp(settings.steps, 8, 512));
    m_shader->SetUniform("u_LightSteps", std::clamp(settings.lightSteps, 0, 32));
    m_shader->SetUniform("u_Absorption", settings.absorption);
    m_shader->SetUniform("u_ShadowStrength", settings.shadowStrength);
    m_shader->SetUniform("u_Ambient", settings.ambient);
    m_shader->SetUniform("u_SmokeColor", settings.smokeColor);
    m_shader->SetUniform("u_ToLight", glm::normalize(toLight));
    m_shader->SetUniform("u_LightColor", lightColor * settings.lightIntensity);
    m_shader->SetUniform("u_Jitter", settings.jitter ? 1.0f : 0.0f);

    // Scene depth (decision D13): the HDR framebuffer bound right now has its depth in a texture. Ask OpenGL
    // for it instead of reaching into the Renderer, so the Renderer's interface does not have to change.
    // Sampling it while the framebuffer is bound is fine here because this pass neither tests nor writes depth.
    GLint depthType = GL_NONE, depthTexture = 0;
    glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                          GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &depthType);
    if (depthType == GL_TEXTURE)
        glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                              GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &depthTexture);
    const bool useDepth = settings.occlusion && depthTexture != 0;
    m_shader->SetUniform("u_SceneDepth", 1);
    m_shader->SetUniform("u_UseSceneDepth", useDepth);
    m_shader->SetUniform("u_HalfSize", how.halfSize);
    GLint sceneFramebuffer = 0, viewport[4] = {};
    if (how.halfSize) {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &sceneFramebuffer);
        glGetIntegerv(GL_VIEWPORT, viewport);
        PrepareHalfSize((viewport[2] + 1) / 2, (viewport[3] + 1) / 2);
        glBindFramebuffer(GL_FRAMEBUFFER, m_half.framebuffer);
        glViewport(0, 0, m_half.width, m_half.height);
    }
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, useDepth ? static_cast<GLuint>(depthTexture) : 0);

    m_shader->SetUniform("u_Light", 3);
    m_shader->SetUniform("u_UseLight", useLight);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_3D, useLight ? m_light->id() : 0);

    m_shader->SetUniform("u_Tint", 2);
    m_shader->SetUniform("u_UseTint", density.HasColour());
    density.BindColour(2);
    density.Bind(0);
    glBindVertexArray(m_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (how.halfSize) {
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(sceneFramebuffer));
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glEnable(GL_BLEND);
        m_compose->Bind();
        m_compose->SetUniform("u_Smoke", 4);
        m_compose->SetUniform("u_SmokeDistance", 5);
        m_compose->SetUniform("u_SceneDepth", 1);  // still bound
        m_compose->SetUniform("u_UseSceneDepth", useDepth);
        m_compose->SetUniform("u_InvViewProj", glm::inverse(camera.GetViewProjection()));
        m_compose->SetUniform("u_CameraPos", camera.GetPosition());
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D, m_half.smoke);
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, m_half.distance);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);
    }
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_3D, 0);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_3D, 0);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_3D, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    ShaderProgram::Unbind();

    // Leave the state the way the Renderer expects it for the next pass.
    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    if (hadCull) glEnable(GL_CULL_FACE);
}

} // namespace smokeviz
