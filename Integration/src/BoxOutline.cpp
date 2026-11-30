#include "smokeviz/BoxOutline.h"

#include "core/Camera.h"
#include "core/ShaderProgram.h"

#include <glad/glad.h>

#include <cmath>
#include <iterator>
#include <vector>

namespace smokeviz {

namespace {
constexpr int kBoxVertices    = 24;
constexpr int kCircleSegments = 48;
constexpr int kSphereVertices = 3 * 2 * kCircleSegments;
} // namespace

BoxOutline::BoxOutline() = default;

BoxOutline::~BoxOutline() {
    if (m_vbo != 0) glDeleteBuffers(1, &m_vbo);
    if (m_vao != 0) glDeleteVertexArrays(1, &m_vao);
}

bool BoxOutline::Init(const std::string& shaderDir) {
    m_shader = std::make_unique<ShaderProgram>(shaderDir + "/box_outline.vert", shaderDir + "/box_outline.frag");

    // 12 edges of the unit cube, two corners each.
    static const float kEdges[] = {
        0, 0, 0, 1, 0, 0,   1, 0, 0, 1, 0, 1,   1, 0, 1, 0, 0, 1,   0, 0, 1, 0, 0, 0,   // bottom
        0, 1, 0, 1, 1, 0,   1, 1, 0, 1, 1, 1,   1, 1, 1, 0, 1, 1,   0, 1, 1, 0, 1, 0,   // top
        0, 0, 0, 0, 1, 0,   1, 0, 0, 1, 1, 0,   1, 0, 1, 1, 1, 1,   0, 0, 1, 0, 1, 1,   // verticals
    };
    // After them, three circles inscribed in the unit cube, one per axis (DrawSphere).
    std::vector<float> vertices(std::begin(kEdges), std::end(kEdges));
    for (int axis = 0; axis < 3; ++axis)
        for (int s = 0; s < kCircleSegments; ++s)
            for (int end = 0; end < 2; ++end) {
                const float a = 2.0f * 3.14159265f * static_cast<float>(s + end) / kCircleSegments;
                float       p[3] = {0.5f, 0.5f, 0.5f};
                p[(axis + 1) % 3] += 0.5f * std::cos(a);
                p[(axis + 2) % 3] += 0.5f * std::sin(a);
                vertices.insert(vertices.end(), p, p + 3);
            }
    if (m_vao == 0) glGenVertexArrays(1, &m_vao);
    if (m_vbo == 0) glGenBuffers(1, &m_vbo);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(float)), vertices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return m_shader->IsValid();
}

void BoxOutline::Draw(const Camera& camera, const glm::vec3& boxMin, const glm::vec3& boxSize,
                      const glm::vec3& color) const {
    DrawLines(camera, boxMin, boxSize, color, 0, kBoxVertices);
}

void BoxOutline::DrawSphere(const Camera& camera, const glm::vec3& centre, float radius, const glm::vec3& color) const {
    DrawLines(camera, centre - glm::vec3(radius), glm::vec3(2.0f * radius), color, kBoxVertices, kSphereVertices);
}

void BoxOutline::DrawLines(const Camera& camera, const glm::vec3& boxMin, const glm::vec3& boxSize,
                           const glm::vec3& color, int first, int count) const {
    if (!m_shader || !m_shader->IsValid() || m_vao == 0) return;
    // Depth test on, so the floor and other opaque objects hide the edges behind them.
    glEnable(GL_DEPTH_TEST);
    m_shader->Bind();
    m_shader->SetUniform("u_ViewProj", camera.GetViewProjection());
    m_shader->SetUniform("u_BoxMin", boxMin);
    m_shader->SetUniform("u_BoxSize", boxSize);
    m_shader->SetUniform("u_Color", color);
    glBindVertexArray(m_vao);
    glDrawArrays(GL_LINES, first, count);
    glBindVertexArray(0);
    ShaderProgram::Unbind();
}

} // namespace smokeviz
