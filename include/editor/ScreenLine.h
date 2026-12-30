/** @file ScreenLine.h A line on top of the editor's scene view. */
#pragma once

#include <glm/glm.hpp>

/// Places and widths are in window units from the view's top left corner. A line that ends in no width is an arrowhead,
/// and one that goes nowhere is a dot.
struct ScreenLine
{
    glm::vec2 from{0.0f};
    glm::vec2 to{0.0f};
    float fromWidth = 1.0f;
    float toWidth = 1.0f;
    glm::vec4 color{1.0f};
};
