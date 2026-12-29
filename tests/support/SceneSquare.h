/** @file SceneSquare.h A square in a small scene, drawn with screen effects and read back. For tests with a window. */
#pragma once

#include "controllers/WindowManager.h"
#include "systems/SceneTarget.h"
#include "util/FrameCapture.h"

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

using Color = std::array<int, 3>;
inline constexpr int kSize = 256;
inline constexpr float kMagenta[3] = {1.0f, 0.0f, 0.8f};

struct Picture
{
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgb;

    /// x and y count from the bottom left, like OpenGL
    Color At(int x, int y) const
    {
        const size_t i = (static_cast<size_t>(height - 1 - y) * width + x) * 3;
        return {rgb[i], rgb[i + 1], rgb[i + 2]};
    }
};

inline void FillRect(int x, int y, int width, int height, const float (&color)[3])
{
    glEnable(GL_SCISSOR_TEST);
    glScissor(x, y, width, height);
    glClearColor(color[0], color[1], color[2], 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
}

/// A square of @p color, 32 pixels wide, in the middle of a black scene at @p left, @p bottom of a gray window
inline Picture DrawSquare(const float (&color)[3], const std::vector<SceneEffect> &effects, int samples = 4, int left = 0, int bottom = 0)
{
    Picture picture;
    const glm::ivec2 window = WindowManager::GetInstance().GetFramebufferSize();
    picture.width = window.x;
    picture.height = window.y;
    FillRect(0, 0, window.x, window.y, {0.5f, 0.5f, 0.5f});

    SceneTarget target;
    const SceneTarget::Rect area = target.Begin({left, bottom, kSize, kSize}, samples, effects);
    FillRect(area.x, area.y, kSize, kSize, {0.0f, 0.0f, 0.0f});
    FillRect(area.x + kSize / 2 - 16, area.y + kSize / 2 - 16, 32, 32, color);
    target.End();
    target.Shutdown();

    std::string error;
    REQUIRE_MESSAGE(FrameCapture::ReadBackBuffer(window.x, window.y, picture.rgb, error), error);
    CHECK(glGetError() == GL_NO_ERROR);
    return picture;
}
