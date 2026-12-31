/** @file ElementStyle.cpp The cascade for one element, lengths and shorthands, and edits of the code. */
#include "editor/ElementStyle.h"

#include "editor/ColorText.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <set>

namespace
{
    constexpr std::array<const char *, 4> kSides{"top", "right", "bottom", "left"}; ///< As shorthands have them

    /// `padding-left` as `padding` and 3
    std::optional<std::pair<std::string, size_t>> SideOf(const std::string &key)
    {
        const size_t dash = key.find('-');
        const std::string shorthand = key.substr(0, dash);
        const auto side = std::find(kSides.begin(), kSides.end(), dash == std::string::npos ? "" : key.substr(dash + 1));
        return (shorthand == "padding" || shorthand == "margin") && side != kSides.end()
                   ? std::make_optional(std::make_pair(shorthand, static_cast<size_t>(side - kSides.begin())))
                   : std::nullopt;
    }

    float Pick(const BoxSides &sides, size_t side)
    {
        return std::array<float, 4>{sides.top, sides.right, sides.bottom, sides.left}[side];
    }

    /// `1px 2px` as four values
    std::array<std::string, 4> Expand(const std::string &value)
    {
        std::vector<std::string> parts = StyleText::Split(value);
        parts.resize(std::clamp<size_t>(parts.size(), 1, 4), "0");
        const std::string right = parts.size() > 1 ? parts[1] : parts[0];
        return {parts[0], right, parts.size() > 2 ? parts[2] : parts[0], parts.size() > 3 ? parts[3] : right};
    }

    /// Four values as briefly as CSS can say them
    std::string Join(const std::array<std::string, 4> &sides)
    {
        const auto &[top, right, bottom, left] = sides;
        const int count = left != right ? 4 : bottom != top ? 3 : right != top ? 2 : 1;
        std::string value = top;
        for (int i = 1; i < count; ++i)
        {
            value += " " + sides[static_cast<size_t>(i)];
        }
        return value;
    }

    bool IsBorderWidth(const std::string &part)
    {
        return StyleLength::Read(part) || part == "thin" || part == "medium" || part == "thick";
    }

    struct Offer
    {
        const char *key;
        const char *label;
        const char *group;
        double min;
        double max;
    };
    /// Sliders. A number can lie past their ends when it is typed or dragged in the picture.
    constexpr Offer kOffers[] = {
        {"width", "Width", "Size", 0, 0}, // To the page's size
        {"height", "Height", "Size", 0, 0},
        {"left", "From the left", "Size", 0, 0},
        {"top", "From the top", "Size", 0, 0},
        {"right", "From the right", "Size", 0, 0},
        {"bottom", "From the bottom", "Size", 0, 0},
        {"border-width", "Border", "Size", 0, 20},
        {"border-radius", "Round corners", "Size", 0, 100},
        {"padding-top", "Top", "Padding", 0, 200},
        {"padding-right", "Right", "Padding", 0, 200},
        {"padding-bottom", "Bottom", "Padding", 0, 200},
        {"padding-left", "Left", "Padding", 0, 200},
        {"margin-top", "Top", "Margin", 0, 200},
        {"margin-right", "Right", "Margin", 0, 200},
        {"margin-bottom", "Bottom", "Margin", 0, 200},
        {"margin-left", "Left", "Margin", 0, 200},
        {"font-size", "Size", "Text", 6, 120},
    };

    bool IsPlace(const std::string &key)
    {
        return std::find(kSides.begin(), kSides.end(), key) != kSides.end();
    }
}

ElementStyle::ElementStyle(const PageCode &code, const PageElements &page, int element, bool onlyThis)
    : m_code(code), m_page(page), m_element(element), m_onlyThis(onlyThis)
{
}

std::string ElementStyle::NameOf(const PageSource::Element &element)
{
    std::string name = element.tag;
    if (const auto *id = element.Find("id"))
    {
        return name + "#" + id->value;
    }
    if (const auto *classes = element.Find("class"))
    {
        for (const auto &part : StyleText::Split(classes->value))
        {
            name += part.find('{') == std::string::npos ? "." + part : "";
        }
    }
    return name;
}

std::optional<StyleRule> ElementStyle::GetAttribute() const
{
    const auto *tag = m_code.FindElement(m_page.elements[static_cast<size_t>(m_element)].source);
    const auto *style = tag ? tag->Find("style") : nullptr;
    return style && style->at > 0 ? std::make_optional(StyleText::ReadAttribute(m_code.html, style->at, style->at + style->value.size()))
                                  : std::nullopt;
}

std::optional<ElementStyle::Found> ElementStyle::Find(const std::vector<std::string> &names) const
{
    using Strength = std::tuple<bool, bool, std::uint32_t, size_t>; ///< !important, attribute, specificity, order
    std::optional<Found> best;
    Strength strongest;
    const auto consider = [&](const StyleRule &rule, int place, std::uint32_t weight)
    {
        for (const auto &declaration : rule.declarations)
        {
            const Strength strength{declaration.important, place == Attribute, weight, place == Attribute ? 0 : static_cast<size_t>(place)};
            if (std::find(names.begin(), names.end(), declaration.name) != names.end() && (!best || strength >= strongest))
            {
                best = Found{declaration, place};
                strongest = strength;
            }
        }
    };
    for (const auto &[rule, weight] : m_page.elements[static_cast<size_t>(m_element)].rules)
    {
        if (rule < m_code.rules.size())
        {
            consider(m_code.rules[rule], static_cast<int>(rule), weight);
        }
    }
    if (const auto attribute = GetAttribute())
    {
        consider(*attribute, Attribute, 0);
    }
    return best;
}

std::optional<ElementStyle::Found> ElementStyle::FindBorder(const std::string &part) const
{
    if (const auto whole = Find({"border", "border-" + part}))
    {
        return whole;
    }
    for (const char *side : {"left", "bottom", "top", "right"})
    {
        const std::string name = std::string("border-") + side;
        if (const auto found = Find({name, name + "-" + part}))
        {
            return found;
        }
    }
    return std::nullopt;
}

int ElementStyle::GetOwnRule() const
{
    if (m_onlyThis)
    {
        return Attribute;
    }
    int best = Attribute;
    std::uint32_t most = 0;
    for (const auto &[place, weight] : m_page.elements[static_cast<size_t>(m_element)].rules)
    {
        if (place >= m_code.rules.size())
        {
            continue;
        }
        const std::string &selector = m_code.rules[place].selector;
        const auto isOwn = [](const std::string &part)
        {
            const auto names = StyleText::NamesOfTarget(part);
            return std::any_of(names.begin(), names.end(), [](const std::string &name) { return name[0] == '.' || name[0] == '#'; });
        };
        const auto parts = StyleText::SplitSelectors(selector);
        // A rule for every div would change much more than was asked for.
        if ((std::any_of(parts.begin(), parts.end(), isOwn) || m_code.CountUsers(selector) == 1) &&
            m_code.rules[place].media.empty() && weight >= most)
        {
            best = static_cast<int>(place);
            most = weight;
        }
    }
    return best;
}

std::pair<bool, size_t> ElementStyle::GetPlace() const
{
    const int rule = GetOwnRule();
    if (rule == Attribute)
    {
        return {true, m_page.elements[static_cast<size_t>(m_element)].source};
    }
    const auto &own = m_code.rules[static_cast<size_t>(rule)];
    return {own.inHtml, own.start};
}

double ElementStyle::Measure(const PageElement &element, const std::string &key) const
{
    if (const auto side = SideOf(key))
    {
        return Pick(side->first == "padding" ? element.padding : element.margin, side->second);
    }
    if (key == "width" || key == "height")
    {
        const glm::vec2 size = element.borderBox ? element.box.size : element.GetContent().size;
        return key == "width" ? size.x : size.y;
    }
    if (key == "font-size")
    {
        return element.fontSize;
    }
    if (key == "border-radius")
    {
        return element.radius;
    }
    if (key == "border-width")
    {
        return std::max({element.border.top, element.border.right, element.border.bottom, element.border.left});
    }
    if (IsPlace(key))
    {
        // From the inside of what is around it. The page itself counts for that if nothing else does.
        const PageElement *around = element.parent >= 0 ? &m_page.elements[static_cast<size_t>(element.parent)] : nullptr;
        const PageBox room = around ? around->box.Grow(around->border, -1.0f) : PageBox{{0.0f, 0.0f}, m_page.size};
        const PageBox outer = element.box.Grow(element.margin);
        return key == "left" ? outer.at.x - room.at.x : key == "top" ? outer.at.y - room.at.y
               : key == "right" ? room.GetEnd().x - outer.GetEnd().x : room.GetEnd().y - outer.GetEnd().y;
    }
    return 0.0;
}

double ElementStyle::Measure(const std::string &key) const
{
    // What the code says is newer than what is drawn.
    std::string value;
    if (const auto side = SideOf(key))
    {
        if (const auto found = Find({side->first, key}))
        {
            value = found->declaration.name == key ? found->declaration.value : Expand(found->declaration.value)[side->second];
        }
    }
    else if (key == "border-width")
    {
        const auto found = FindBorder("width");
        for (const auto &part : StyleText::Split(found ? found->declaration.value : ""))
        {
            value = value.empty() && IsBorderWidth(part) ? part : value;
        }
    }
    else if (const auto found = Find({key}))
    {
        value = StyleText::Split(found->declaration.value + " auto")[0];
    }
    const auto length = StyleLength::Read(value);
    return length && (length->unit == "px" || length->number == 0.0) ? length->number
                                                                     : Measure(m_page.elements[static_cast<size_t>(m_element)], key);
}

bool ElementStyle::IsBold() const
{
    for (int at = m_element; at >= 0; at = m_page.elements[static_cast<size_t>(at)].parent)
    {
        if (const auto found = at == m_element ? Find({"font-weight"}) : ElementStyle(m_code, m_page, at).Find({"font-weight"}))
        {
            const std::string &value = found->declaration.value;
            return value == "bold" || value == "bolder" || std::atoi(value.c_str()) >= 600;
        }
    }
    const auto *tag = m_code.FindElement(m_page.elements[static_cast<size_t>(m_element)].source);
    return tag && std::set<std::string>{"b", "strong", "th", "h1", "h2", "h3", "h4", "h5", "h6"}.count(tag->tag) != 0;
}

std::vector<EditorSetting> ElementStyle::GetSettings() const
{
    const PageElement &element = m_page.elements[static_cast<size_t>(m_element)];
    std::vector<EditorSetting> settings;
    for (const Offer &offer : kOffers)
    {
        const std::string key = offer.key;
        // `right` and `bottom` only where the code uses them
        if (IsPlace(key) && (!element.isPlaced || ((key == "right" || key == "bottom") && !Sets(key))))
        {
            continue;
        }
        SettingControl control;
        control.kind = SettingControl::Kind::Slider;
        control.key = key;
        control.label = offer.label;
        if ((key == "width" || key == "height") && !element.borderBox)
        {
            control.label += " inside"; // CSS leaves the padding and the border out.
        }
        control.group = offer.group;
        control.min = offer.min;
        const bool across = key == "width" || key == "left" || key == "right";
        control.max = offer.max > 0.0 ? offer.max : std::max(static_cast<double>(across ? m_page.size.x : m_page.size.y), 1.0);
        control.digits = 0;
        if ((key == "width" || key == "height") && element.isInline)
        {
            continue; // Words take the room they need.
        }
        const double value = Measure(key);
        EditorSetting setting = EditorSetting::Of(control, StyleLength::Write(value, ""), Sets(key));
        setting.value = StyleLength::Write(value, "");
        settings.push_back(setting);
    }
    const auto choose = [&](const std::string &key, const std::string &label, const std::string &value,
                            const std::vector<std::pair<std::string, std::string>> &options)
    {
        SettingControl control;
        control.kind = SettingControl::Kind::Choice;
        control.key = key;
        control.label = label;
        control.group = "Text";
        control.options = options;
        settings.push_back(EditorSetting::Of(control, value, Sets(key)));
    };
    choose("font-weight", "Weight", IsBold() ? "bold" : "normal", {{"normal", "Normal"}, {"bold", "Bold"}});
    choose("text-align", "Lines", element.align, {{"left", "Left"}, {"center", "Middle"}, {"right", "Right"}});
    for (const auto &[key, label] : {std::pair<std::string, std::string>("color", "Text"), {"background-color", "Background"}, {"border-color", "Border"}})
    {
        SettingControl control;
        control.kind = SettingControl::Kind::Color;
        control.key = key;
        control.label = label;
        control.group = "Colors";
        settings.push_back(EditorSetting::Of(control, GetColor(key), Sets(key)));
    }
    return settings;
}

std::string ElementStyle::GetColor(const std::string &key) const
{
    const PageElement &element = m_page.elements[static_cast<size_t>(m_element)];
    const auto found = key == "color" ? Find({key}) : key == "border-color" ? FindBorder("color") : Find({"background", "background-color"});
    for (const auto &part : StyleText::Split(found ? found->declaration.value : ""))
    {
        if (ColorText::Read(part))
        {
            return part;
        }
    }
    return ColorText::Write(key == "color" ? element.color : key == "border-color" ? element.borderColor : element.background);
}

bool ElementStyle::WriteColor(const std::string &key, const std::string &color, std::string &error)
{
    if (key == "color")
    {
        return Put(Find({key}), key, color, error);
    }
    const bool isBorder = key == "border-color";
    const auto found = isBorder ? FindBorder("color") : Find({"background", "background-color"});
    if (!found)
    {
        // Without a width, a border's color would show nothing.
        const bool none = isBorder && Measure(m_page.elements[static_cast<size_t>(m_element)], "border-width") == 0.0;
        return Put(found, isBorder ? (none ? "border" : key) : "background", none ? "1px solid " + color : color, error);
    }
    std::vector<std::string> parts = StyleText::Split(found->declaration.value);
    if (!isBorder && std::any_of(parts.begin(), parts.end(), [](const std::string &part)
                                 { return part.find("gradient(") != std::string::npos || part.rfind("url(", 0) == 0; }))
    {
        error = "A gradient or a picture covers the background. Change that one in the code.";
        return false;
    }
    const auto old = std::find_if(parts.begin(), parts.end(), ColorText::IsColor);
    if (old != parts.end())
    {
        *old = color;
    }
    else if (parts == std::vector<std::string>{"none"})
    {
        parts = isBorder ? std::vector<std::string>{"1px", "solid", color} : std::vector<std::string>{color};
    }
    else
    {
        parts.push_back(color);
    }
    std::string value;
    for (const auto &part : parts)
    {
        value += (value.empty() ? "" : " ") + part;
    }
    return Put(found, found->declaration.name, value, error);
}

void ElementStyle::Replace(bool inHtml, const std::string &text, size_t at)
{
    m_code = inHtml ? PageCode::Read(text, m_code.css) : PageCode::Read(m_code.html, text);
    m_atHtml = inHtml;
    m_at = at;
}

bool ElementStyle::Put(const std::optional<Found> &found, const std::string &name, const std::string &value, std::string &error)
{
    if (found && found->declaration.value.find("{{") != std::string::npos)
    {
        error = "The page's values set this: " + found->declaration.value;
        return false;
    }
    if (found && (!m_onlyThis || found->rule == Attribute))
    {
        const bool inHtml = found->rule == Attribute || m_code.rules[static_cast<size_t>(found->rule)].inHtml;
        Replace(inHtml, StyleText::Change(inHtml ? m_code.html : m_code.css, found->declaration, value), found->declaration.start);
        return true;
    }
    if (const int own = GetOwnRule(); own != Attribute)
    {
        const auto rule = m_code.rules[static_cast<size_t>(own)];
        const std::string text = StyleText::Add(rule.inHtml ? m_code.html : m_code.css, rule, name, value);
        Replace(rule.inHtml, text, text.find(name + ": " + value, rule.declarations.empty() ? rule.inside : rule.declarations.back().valueEnd));
        return true;
    }

    const size_t source = m_page.elements[static_cast<size_t>(m_element)].source;
    const auto *tag = m_code.FindElement(source);
    if (!tag || tag->Find(":style") || tag->Find("v-bind:style"))
    {
        error = "This element has no rule of its own, and its values set its style.";
        return false;
    }
    // Only !important is stronger than an attribute.
    const std::string strong = found && found->declaration.important ? value + " !important" : value;
    std::string html = m_code.html;
    const auto *style = tag->Find("style");
    if (style && style->at > 0 && style->quoted)
    {
        html = StyleText::Add(html, *GetAttribute(), name, strong);
    }
    else if (style && style->at > 0)
    {
        html.replace(style->at, style->value.size(), "\"" + style->value + "; " + name + ": " + strong + "\"");
    }
    else
    {
        html.insert(tag->attributesEnd, " style=\"" + name + ": " + strong + "\"");
    }
    Replace(true, html, html.find(name + ": " + strong, source));
    return true;
}

bool ElementStyle::Write(const std::string &key, const std::optional<std::string> &value, std::string &error)
{
    if (!value)
    {
        const auto found = Find({key});
        if (found)
        {
            const bool inHtml = found->rule == Attribute || m_code.rules[static_cast<size_t>(found->rule)].inHtml;
            Replace(inHtml, StyleText::Remove(inHtml ? m_code.html : m_code.css, found->declaration), found->declaration.start);
        }
        return found.has_value();
    }
    if (key == "font-weight" || key == "text-align")
    {
        return Put(Find({key}), key, *value, error);
    }

    if (key == "color" || key == "background-color" || key == "border-color")
    {
        return WriteColor(key, *value, error);
    }

    // A length keeps the unit it has, if that is drawn at all.
    const double pixels = std::strtod(value->c_str(), nullptr);
    const double drawn = Measure(m_page.elements[static_cast<size_t>(m_element)], key);
    const auto write = [&](const std::string &before)
    {
        const auto length = StyleLength::Read(before);
        const bool keeps = length && !length->unit.empty() && length->unit != "px" && std::abs(drawn) >= 0.5 && length->number != 0.0;
        return keeps ? StyleLength::Write(pixels * length->number / drawn, length->unit) : StyleLength::Write(pixels);
    };
    if (const auto side = SideOf(key))
    {
        const auto found = Find({side->first, key});
        if (!found || found->declaration.name == key)
        {
            return Put(found, key, write(found ? found->declaration.value : ""), error);
        }
        if (m_onlyThis && found->rule != Attribute)
        {
            return Put(found, key, write(""), error);
        }
        auto sides = Expand(found->declaration.value);
        sides[side->second] = write(sides[side->second]);
        return Put(found, side->first, Join(sides), error);
    }
    if (key == "border-width")
    {
        const auto found = FindBorder("width");
        if (!found)
        {
            return Put(found, "border", write("") + " solid", error);
        }
        const std::string &name = found->declaration.name;
        std::string changed;
        bool done = false;
        for (const auto &part : StyleText::Split(found->declaration.value))
        {
            if (IsBorderWidth(part))
            {
                changed += done ? "" : write(part) + " ";
                done = true;
                continue;
            }
            changed += part + " ";
        }
        changed = done ? changed : write("") + (changed == "none " ? " solid " : " " + changed);
        changed.pop_back();
        return Put(found, name, changed, error);
    }
    const auto found = Find({key});
    return Put(found, key, write(found ? found->declaration.value : ""), error);
}

std::optional<ElementStyle::Edit> ElementStyle::Set(const Values &values, std::string &error) const
{
    ElementStyle changed = *this;
    Values rest = values;
    // Several sides that nothing sets yet are one shorthand.
    for (const std::string shorthand : {"padding", "margin"})
    {
        std::array<std::string, 4> sides;
        size_t given = 0;
        for (size_t side = 0; side < 4; ++side)
        {
            const std::string key = shorthand + "-" + kSides[side];
            const auto value = std::find_if(values.begin(), values.end(), [&](const auto &entry) { return entry.first == key && entry.second; });
            const double drawn = Measure(m_page.elements[static_cast<size_t>(m_element)], key);
            const double pixels = value != values.end() ? std::strtod(value->second->c_str(), nullptr) : drawn;
            sides[side] = pixels == 0.0 ? "0" : StyleLength::Write(pixels);
            given += value != values.end() ? 1 : 0;
        }
        if (given < 2 || Find({shorthand, shorthand + "-top", shorthand + "-right", shorthand + "-bottom", shorthand + "-left"}))
        {
            continue;
        }
        if (!changed.Put(std::nullopt, shorthand, Join(sides), error))
        {
            return std::nullopt;
        }
        rest.erase(std::remove_if(rest.begin(), rest.end(), [&](const auto &entry)
                                  { const auto side = SideOf(entry.first); return side && side->first == shorthand; }), rest.end());
    }
    for (const auto &[key, value] : rest)
    {
        if (!changed.Write(key, value, error))
        {
            return std::nullopt;
        }
    }
    return Edit{changed.m_code, changed.m_atHtml, changed.m_at};
}
