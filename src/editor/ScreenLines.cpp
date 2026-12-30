/** @file ScreenLines.cpp Each line is two triangles, a little wider than the line so that its edge can fade. */
#include "editor/ScreenLines.h"

#include "util/Shader.h"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace
{
    struct Vertex
    {
        glm::vec2 at;     ///< -1 to 1 across the viewport
        glm::vec2 inside; ///< Pixels along the line from its start, and across from its middle
        glm::vec3 shape;  ///< Pixels: half the width at the start and at the end, and the length
        glm::vec4 color;
    };
}

ScreenLines::ScreenLines() = default;
ScreenLines::~ScreenLines() = default;

void ScreenLines::Initialize()
{
    m_shader = std::make_unique<Shader>("../res/shaders/ScreenLines.shader");
    glGenVertexArrays(1, &m_vertexArray);
    glGenBuffers(1, &m_vertices);
    glBindVertexArray(m_vertexArray);
    glBindBuffer(GL_ARRAY_BUFFER, m_vertices);
    const auto attribute = [](GLuint index, GLint count, size_t offset)
    {
        glEnableVertexAttribArray(index);
        glVertexAttribPointer(index, count, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<const void *>(offset));
    };
    attribute(0, 2, offsetof(Vertex, at));
    attribute(1, 2, offsetof(Vertex, inside));
    attribute(2, 3, offsetof(Vertex, shape));
    attribute(3, 4, offsetof(Vertex, color));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void ScreenLines::Shutdown()
{
    m_shader.reset();
    glDeleteVertexArrays(1, &m_vertexArray);
    glDeleteBuffers(1, &m_vertices);
    m_vertexArray = m_vertices = 0;
}

void ScreenLines::Draw(const std::vector<ScreenLine> &lines, const glm::vec2 &size, float pixelScale)
{
    if (!m_shader || lines.empty())
    {
        return;
    }
    std::vector<Vertex> vertices;
    vertices.reserve(lines.size() * 6);
    for (const ScreenLine &line : lines)
    {
        const glm::vec2 way = (line.to - line.from) * pixelScale;
        const float length = glm::length(way);
        const glm::vec2 along = length > 0.0f ? way / length : glm::vec2(1.0f, 0.0f);
        const glm::vec2 across(-along.y, along.x);
        const glm::vec3 shape(line.fromWidth * pixelScale / 2.0f, line.toWidth * pixelScale / 2.0f, length);
        const float room = std::max(shape.x, shape.y) + 1.0f; ///< For the round ends and the fading edge
        const auto corner = [&](bool end, float side)
        {
            const float past = end ? room : -room;
            const float beside = side * room;
            const glm::vec2 pixel = (end ? line.to : line.from) * pixelScale + along * past + across * beside;
            const glm::vec2 share = pixel / (size * pixelScale);
            vertices.push_back({{share.x * 2.0f - 1.0f, 1.0f - share.y * 2.0f},
                                {(end ? length : 0.0f) + past, beside},
                                shape,
                                line.color});
        };
        for (const auto &[end, side] : {std::pair(false, -1.0f), {true, -1.0f}, {true, 1.0f},
                                        {false, -1.0f}, {true, 1.0f}, {false, 1.0f}})
        {
            corner(end, side);
        }
    }

    const GLboolean depth = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean blend = glIsEnabled(GL_BLEND);
    const GLboolean cull = glIsEnabled(GL_CULL_FACE);
    GLint source = GL_ONE, target = GL_ZERO;
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &source);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &target);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    m_shader->Use();
    glBindVertexArray(m_vertexArray);
    glBindBuffer(GL_ARRAY_BUFFER, m_vertices);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)), vertices.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices.size()));
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
    glUseProgram(0);

    glBlendFunc(static_cast<GLenum>(source), static_cast<GLenum>(target));
    depth ? glEnable(GL_DEPTH_TEST) : glDisable(GL_DEPTH_TEST);
    cull ? glEnable(GL_CULL_FACE) : glDisable(GL_CULL_FACE);
    blend ? glEnable(GL_BLEND) : glDisable(GL_BLEND);
}
