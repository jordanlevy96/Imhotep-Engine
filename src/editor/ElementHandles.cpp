/** @file ElementHandles.cpp Places, draws and drags the handles of a page's element. */
#include "editor/ElementHandles.h"

#include <algorithm>
#include <cmath>

namespace
{
    constexpr float kReach = 9.0f;     ///< From the middle of a handle, in window units
    constexpr float kDot = 11.0f;
    constexpr float kTickSize = 14.0f; ///< Length of a padding handle
    constexpr float kLeastRoom = 44.0f; ///< Of the box, for handles inside of it
    constexpr float kApart = 13.0f;    ///< Between handles on the same side

    const glm::vec4 kBox(1.0f, 0.62f, 0.18f, 1.0f);
    const glm::vec4 kPadding(0.45f, 0.9f, 0.55f, 0.95f);
    const glm::vec4 kMargin(0.45f, 0.72f, 1.0f, 0.95f);
    const glm::vec4 kLit(1.0f);
    const glm::vec4 kDark(0.05f, 0.05f, 0.07f, 0.9f);

    const char *SideName(const glm::ivec2 &way)
    {
        return way.x < 0 ? "left" : way.x > 0 ? "right" : way.y < 0 ? "top" : "bottom";
    }

    float Of(const BoxSides &sides, const glm::ivec2 &way)
    {
        return way.x < 0 ? sides.left : way.x > 0 ? sides.right : way.y < 0 ? sides.top : sides.bottom;
    }

    glm::vec4 ColorOf(ElementHandle::Kind kind)
    {
        return kind == ElementHandle::Kind::Padding ? kPadding : kind == ElementHandle::Kind::Margin ? kMargin : kBox;
    }

    /// On the edge of a box, in the middle of a side or at a corner
    glm::vec2 OnEdge(const PageBox &box, const glm::ivec2 &way)
    {
        return box.at + box.size * (glm::vec2(way) + 1.0f) * 0.5f;
    }
}

std::vector<ElementHandle> ElementHandle::Of(const PageElement &element, float scale)
{
    const PageBox box{element.box.at * scale, element.box.size * scale};
    std::vector<ElementHandle> handles;
    const std::vector<glm::ivec2> sides{{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
    handles.push_back({Kind::Size, {1, 1}, OnEdge(box, {1, 1})});
    handles.push_back({Kind::Size, {1, 0}, OnEdge(box, {1, 0})});
    handles.push_back({Kind::Size, {0, 1}, OnEdge(box, {0, 1})});
    for (const glm::ivec2 &way : sides)
    {
        const glm::vec2 out(way);
        // At the inner edge of the padding and the outer one of the margin, but never on top of the size's handles.
        const float padding = std::max((::Of(element.padding, way) + ::Of(element.border, way)) * scale, kApart);
        const float across = way.x != 0 ? box.size.x : box.size.y;
        if (std::min(box.size.x, box.size.y) >= kLeastRoom * 0.6f && across >= kLeastRoom && padding < across / 2.0f)
        {
            handles.push_back({Kind::Padding, way, OnEdge(box, way) - out * padding});
        }
        handles.push_back({Kind::Margin, way, OnEdge(box, way) + out * std::max(::Of(element.margin, way) * scale, kApart)});
    }
    return handles;
}

std::optional<ElementHandle> ElementHandle::FindAt(const PageElement &element, float scale, const glm::vec2 &mouse)
{
    std::optional<ElementHandle> nearest;
    float least = kReach;
    for (const auto &handle : Of(element, scale))
    {
        if (const float away = glm::distance(handle.at, mouse); away < least)
        {
            least = away;
            nearest = handle;
        }
    }
    if (!nearest && PageBox{element.box.at * scale, element.box.size * scale}.Contains(mouse))
    {
        return ElementHandle{Kind::Body, {0, 0}, mouse};
    }
    return nearest;
}

std::vector<ScreenLine> ElementHandle::Outline(const PageBox &box, float scale, const glm::vec4 &color, float width)
{
    const glm::vec2 a = box.at * scale;
    const glm::vec2 b = box.GetEnd() * scale;
    std::vector<ScreenLine> lines;
    for (const auto &[from, to] : {std::pair(a, glm::vec2(b.x, a.y)), {glm::vec2(b.x, a.y), b}, {b, glm::vec2(a.x, b.y)}, {glm::vec2(a.x, b.y), a}})
    {
        lines.push_back({from, to, width, width, color});
    }
    return lines;
}

std::vector<ScreenLine> ElementHandle::Draw(const PageElement &element, float scale, const std::optional<ElementHandle> &lit)
{
    std::vector<ScreenLine> lines;
    const auto add = [&lines](const std::vector<ScreenLine> &more) { lines.insert(lines.end(), more.begin(), more.end()); };
    const auto faint = [](glm::vec4 color) { color.a = 0.55f; return color; };
    const auto any = [](const BoxSides &sides) { return sides.top != 0.0f || sides.right != 0.0f || sides.bottom != 0.0f || sides.left != 0.0f; };
    if (any(element.margin))
    {
        add(Outline(element.box.Grow(element.margin), scale, faint(kMargin), 1.0f));
    }
    if (any(element.padding))
    {
        add(Outline(element.GetContent(), scale, faint(kPadding), 1.0f));
    }
    add(Outline(element.box, scale, kDark, 4.0f)); // So that it shows on any picture.
    add(Outline(element.box, scale, kBox, 2.0f));

    for (const auto &handle : Of(element, scale))
    {
        const bool on = lit && *lit == handle;
        const glm::vec4 color = on ? kLit : ColorOf(handle.kind);
        const float size = on ? 3.0f : 0.0f;
        if (handle.kind == Kind::Padding)
        {
            const glm::vec2 along = glm::vec2(handle.way.y != 0, handle.way.x != 0) * kTickSize * 0.5f;
            lines.push_back({handle.at - along, handle.at + along, 7.0f + size, 7.0f + size, kDark});
            lines.push_back({handle.at - along, handle.at + along, 4.0f + size, 4.0f + size, color});
            continue;
        }
        const float dot = (handle.kind == Kind::Margin ? kDot - 3.0f : kDot) + size;
        lines.push_back({handle.at, handle.at, dot + 3.0f, dot + 3.0f, kDark});
        lines.push_back({handle.at, handle.at, dot, dot, color});
    }
    return lines;
}

double ElementDrag::Edge(const PageElement &element, const ElementHandle &handle, int dimension)
{
    // A body is held by its start, a size by its end.
    const glm::vec2 place = handle.kind == ElementHandle::Kind::Body ? element.box.at : element.box.GetEnd();
    return place[dimension];
}

double ElementDrag::Drawn(const PageElement &element, const std::string &key)
{
    const PageBox content = element.GetContent();
    return key == "width" ? content.size.x : key == "height" ? content.size.y
           : key == "padding-left" ? element.padding.left : key == "padding-top" ? element.padding.top
           : key == "margin-left" ? element.margin.left : key == "margin-top" ? element.margin.top : 0.0;
}

ElementDrag::ElementDrag(const ElementHandle &handle, const PageElement &element, const ElementStyle &style, bool single, bool size)
    : m_handle(handle)
{
    using Kind = ElementHandle::Kind;
    const auto add = [&](const std::vector<std::string> &keys, const std::string &name, const std::string &where, int dimension,
                         double sign, bool learns, double least)
    {
        Part part;
        part.keys = keys;
        part.name = name;
        part.where = where;
        part.dimension = dimension;
        part.sign = sign;
        part.start = part.value = style.Measure(keys.front());
        part.least = std::min(least, part.start);
        part.learns = learns;
        part.edge = Edge(element, handle, dimension);
        part.drawn = Drawn(element, keys.front());
        m_parts.push_back(part);
    };
    switch (handle.kind)
    {
    case Kind::Size:
    {
        const PageBox content = element.GetContent();
        for (const int dimension : {0, 1})
        {
            if (handle.way[dimension] == 0)
            {
                continue;
            }
            const std::string key = dimension == 0 ? "width" : "height";
            // A box that is as large as its words grows by the room around them. A width would leave the words behind.
            const bool wraps = !style.Sets(key) && content.size[dimension] > 0.5f && !(dimension == 0 && element.fillsParent);
            if ((wraps && !size) || element.isInline)
            {
                add(dimension == 0 ? std::vector<std::string>{"padding-left", "padding-right"} : std::vector<std::string>{"padding-top", "padding-bottom"},
                    "Padding", dimension == 0 ? "left and right" : "top and bottom", dimension, 1.0, true, 0.0);
            }
            else
            {
                add({key}, dimension == 0 ? "Width" : "Height", "", dimension, 1.0, true, 0.0);
            }
        }
        break;
    }
    case Kind::Padding:
    case Kind::Margin:
    {
        const bool padding = handle.kind == Kind::Padding;
        const std::string name = padding ? "padding-" : "margin-";
        const std::string side = SideName(handle.way);
        const std::string other = SideName(-handle.way);
        const int dimension = handle.way.x != 0 ? 0 : 1;
        // Out for the margin, in for the padding
        const double sign = (handle.way[dimension] > 0) == padding ? -1.0 : 1.0;
        const bool both = padding && !single && std::abs(style.Measure(name + side) - style.Measure(name + other)) < 0.5;
        if (both)
        {
            add({name + side, name + other}, "Padding", dimension == 0 ? "left and right" : "top and bottom", dimension, sign, false, 0.0);
        }
        else
        {
            add({name + side}, padding ? "Padding" : "Margin", side, dimension, sign, false, 0.0);
        }
        break;
    }
    case Kind::Body:
    {
        constexpr double anywhere = -1e6; // A margin below 0 moves up or to the left.
        if (element.isPlaced)
        {
            const bool right = style.Sets("right") && !style.Sets("left");
            const bool bottom = style.Sets("bottom") && !style.Sets("top");
            add({right ? "right" : "left"}, right ? "From the right" : "From the left", "", 0, right ? -1.0 : 1.0, false, anywhere);
            add({bottom ? "bottom" : "top"}, bottom ? "From the bottom" : "From the top", "", 1, bottom ? -1.0 : 1.0, false, anywhere);
        }
        else if (!element.isInline)
        {
            add({"margin-left"}, "Margin", "left", 0, 1.0, true, anywhere);
            add({"margin-top"}, "Margin", "top", 1, 1.0, true, anywhere);
            m_oneWay = true;
        }
        else
        {
            add({"margin-left"}, "Margin", "left", 0, 1.0, true, anywhere); // Above and below, words keep their lines.
        }
        break;
    }
    }
}

ElementStyle::Values ElementDrag::To(const glm::vec2 &moved)
{
    if (m_oneWay && m_chosen < 0)
    {
        m_chosen = std::abs(moved.y) >= std::abs(moved.x) ? 1 : 0;
    }
    ElementStyle::Values values;
    for (size_t i = 0; i < m_parts.size(); ++i)
    {
        Part &part = m_parts[i];
        if (m_chosen >= 0 && static_cast<int>(i) != m_chosen)
        {
            continue;
        }
        const double value = std::max(std::round(part.start + part.sign * static_cast<double>(moved[part.dimension]) / part.gives), part.least);
        if (value == part.value)
        {
            continue; // A direction that the mouse doesn't go in stays out of the code.
        }
        part.value = value;
        for (const auto &key : part.keys)
        {
            values.emplace_back(key, StyleLength::Write(value, ""));
        }
    }
    return values;
}

void ElementDrag::Learn(const PageElement &now)
{
    for (Part &part : m_parts)
    {
        const double changed = Drawn(now, part.keys.front()) - part.drawn;
        if (part.learns && std::abs(changed) >= 4.0)
        {
            const double gave = (Edge(now, m_handle, part.dimension) - part.edge) / changed;
            // Where nothing moves, such as at the end of its room, the value still follows the mouse.
            part.gives = gave < 0.2 ? 1.0 : std::min(gave, 4.0);
        }
    }
}

std::string ElementDrag::Describe() const
{
    std::string text;
    for (size_t i = 0; i < m_parts.size(); ++i)
    {
        const Part &part = m_parts[i];
        if (m_chosen >= 0 && static_cast<int>(i) != m_chosen)
        {
            continue;
        }
        text += (text.empty() ? "" : ", ") + part.name + " " + StyleLength::Write(part.value) + (part.where.empty() ? "" : " " + part.where);
    }
    return text;
}
