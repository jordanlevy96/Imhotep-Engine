/** @file ScreenLines.h Draws lines, arrowheads and dots on top of the editor's scene view. */
#pragma once

#include "editor/ScreenLine.h"

#include <glad/glad.h>

#include <memory>
#include <vector>

class Shader;

/// Smooth lines as wide on screen from any distance. Main thread only, like all drawing.
class ScreenLines
{
public:
    ScreenLines();
    ~ScreenLines();

    void Initialize();
    void Shutdown();
    /// Draws into the current viewport, which is @p size window units large, with @p pixelScale pixels to each.
    void Draw(const std::vector<ScreenLine> &lines, const glm::vec2 &size, float pixelScale);

private:
    std::unique_ptr<Shader> m_shader;
    GLuint m_vertexArray = 0;
    GLuint m_vertices = 0;
};
