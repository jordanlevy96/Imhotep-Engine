/** @file PageElements.h Where each element of a laid-out page is, what it looks like, and which rules it follows. */
#pragma once

#include "editor/StyleText.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace litehtml
{
    class document;
}

/// Something for each side of a box, in the order that CSS has them
struct BoxSides
{
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    float left = 0.0f;
};

/// A rectangle in CSS pixels of the page
struct PageBox
{
    glm::vec2 at{0.0f};
    glm::vec2 size{0.0f};

    glm::vec2 GetEnd() const { return at + size; }
    bool Contains(const glm::vec2 &place) const
    {
        return place.x >= at.x && place.y >= at.y && place.x < at.x + size.x && place.y < at.y + size.y;
    }
    /// Larger by this much on each side, or smaller by less than nothing
    PageBox Grow(const BoxSides &by, float times = 1.0f) const
    {
        return {at - glm::vec2(by.left, by.top) * times, size + glm::vec2(by.left + by.right, by.top + by.bottom) * times};
    }
};

struct PageElement
{
    size_t source = 0; ///< Where its tag starts in the template (TemplateParser::MarkSources)
    int copy = 0;      ///< Which one it is of those from the same tag, as a v-for makes
    int parent = -1;   ///< Place in PageElements::elements, or -1

    PageBox box;       ///< With its border, which is what one sees
    PageBox seen;      ///< The part of it that no `overflow` cuts off
    BoxSides border;
    BoxSides padding;
    BoxSides margin;

    float fontSize = 16.0f;
    std::string align;       ///< left, center, right or justify
    glm::vec4 color{1.0f};   ///< Red, green, blue and how solid, from 0 to 1, as are the others
    glm::vec4 background{0.0f};
    glm::vec4 borderColor{0.0f};
    float radius = 0.0f;

    bool isInline = false;   ///< Runs along with the text, so it has no size of its own
    bool isPlaced = false;   ///< position: absolute or fixed
    bool borderBox = false;  ///< Its width and height include padding and border.
    bool fillsParent = false; ///< As wide as there is room, whatever is inside

    /// A rule that it follows: its place in the list given to Read(), and what CSS calls its specificity
    std::vector<std::pair<size_t, std::uint32_t>> rules;

    std::vector<int> layer; ///< Later in order is drawn later.

    PageBox GetContent() const { return box.Grow(border, -1.0f).Grow(padding, -1.0f); }
};

struct PageElements
{
    std::vector<PageElement> elements; ///< Those that show, parents before what is inside them
    glm::vec2 size{0.0f};              ///< Of the page

    /// Runs on the thread that has the document (HTMLRendererMT::SetInspector).
    static PageElements Read(const std::shared_ptr<litehtml::document> &document, const std::vector<StyleRule> &rules);

    /// The one on top at a place, or -1
    int FindAt(const glm::vec2 &place) const;
    int Find(size_t source, int copy) const;
    int CountFrom(size_t source) const;
};
