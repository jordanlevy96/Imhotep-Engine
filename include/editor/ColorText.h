/** @file ColorText.h Colors as CSS writes them, and as a color picker has them. */
#pragma once

#include <glm/glm.hpp>

#include <optional>
#include <string>
#include <vector>

/// A color is red, green, blue and how solid it is, each from 0 to 1.
namespace ColorText
{
    /// `#0f0`, `#00ff00`, `#00ff0080`, `rgb(0, 255, 0)` or `rgba(0, 255, 0, 0.5)`. Not names, such as red.
    std::optional<glm::vec4> Read(const std::string &text);

    /// In the way that @p like is written, if that can say it. One that isn't solid needs rgba().
    std::string Write(const glm::vec4 &color, const std::string &like = "");

    /// Whether a part of a value such as `3px solid red` can be its color
    bool IsColor(const std::string &part);

    /// Every color written in a style sheet, once each, those that are used most first
    std::vector<std::string> List(const std::string &css, size_t most);

    /// Hue, how colorful, how bright and how solid, each from 0 to 1, and back
    glm::vec4 ToHue(const glm::vec4 &color);
    glm::vec4 FromHue(const glm::vec4 &hue);
}
