/** @file ElementHandles.h Handles around the selected element of a page, and what dragging them changes. */
#pragma once

#include "editor/ElementStyle.h"
#include "editor/PageElements.h"
#include "editor/ScreenLine.h"

#include <glm/glm.hpp>

#include <optional>
#include <string>
#include <vector>

struct ElementHandle
{
    enum class Kind
    {
        Body, ///< The element itself: moves it
        Size,
        Padding,
        Margin
    };

    Kind kind = Kind::Body;
    glm::ivec2 way{0}; ///< The side it is on: -1 is left or up, 1 right or down. The corner has both.
    glm::vec2 at{0.0f}; ///< In the picture, in window units

    bool operator==(const ElementHandle &other) const { return kind == other.kind && way == other.way; }

    /**
     * @brief Those that an element has
     * @param scale Window units for each CSS pixel in the picture
     */
    static std::vector<ElementHandle> Of(const PageElement &element, float scale);

    /// The one under the mouse, or the element's body, or nothing
    static std::optional<ElementHandle> FindAt(const PageElement &element, float scale, const glm::vec2 &mouse);

    /// The element's outline, padding, margin and handles, with one of them lit
    static std::vector<ScreenLine> Draw(const PageElement &element, float scale, const std::optional<ElementHandle> &lit);

    /// A thin outline, for an element under the mouse or one that changes along
    static std::vector<ScreenLine> Outline(const PageBox &box, float scale, const glm::vec4 &color, float width);
};

/**
 * @brief Turns the mouse's way into values
 *
 * What a value does to the picture depends on the page: in a centered menu, 10 more pixels of width move the edge by 5.
 * So the drag looks at what its last values did (Learn()), and the edge stays under the mouse.
 */
class ElementDrag
{
public:
    /**
     * @param single Only the side that is held, not the one across from it too
     * @param size Set width and height, also where the size comes from what is inside
     */
    ElementDrag(const ElementHandle &handle, const PageElement &element, const ElementStyle &style, bool single, bool size);

    /// @param moved In CSS pixels, since the start
    ElementStyle::Values To(const glm::vec2 &moved);

    void Learn(const PageElement &now);

    /// What it changes, in words: `Padding 24px left and right`
    std::string Describe() const;

    const ElementHandle &GetHandle() const { return m_handle; }

private:
    struct Part
    {
        std::vector<std::string> keys;
        std::string name;    ///< For Describe()
        std::string where;
        int dimension = 0;   ///< 0 across, 1 down
        double start = 0.0;
        double least = 0.0;
        double sign = 1.0;   ///< -1 where the value grows to the left or up
        bool learns = false; ///< The box's edge should follow the mouse.
        double edge = 0.0;   ///< Where that edge started
        double drawn = 0.0;  ///< The value as it was drawn at the start
        double gives = 1.0;  ///< How far the edge moves for each pixel of the value
        double value = 0.0;  ///< Now
    };

    static double Edge(const PageElement &element, const ElementHandle &handle, int dimension);
    static double Drawn(const PageElement &element, const std::string &key);

    ElementHandle m_handle;
    std::vector<Part> m_parts;
    bool m_oneWay = false; ///< Only the direction that the drag starts in
    int m_chosen = -1;
};
