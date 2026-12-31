/** @file ColorText.cpp Reads and writes colors. */
#include "editor/ColorText.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <utility>

namespace
{
    bool IsHex(const std::string &text)
    {
        return (text.size() == 4 || text.size() == 5 || text.size() == 7 || text.size() == 9) && text[0] == '#' &&
               std::all_of(text.begin() + 1, text.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
    }

    std::string Lower(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    }

    bool SameColor(const glm::vec4 &a, const glm::vec4 &b)
    {
        const glm::vec4 away = glm::abs(a - b);
        return std::max({away.x, away.y, away.z, away.w}) < 0.5f / 255.0f;
    }
}

std::optional<glm::vec4> ColorText::Read(const std::string &text)
{
    glm::vec4 color(0.0f, 0.0f, 0.0f, 1.0f);
    if (IsHex(text))
    {
        const size_t width = text.size() > 5 ? 2 : 1;
        for (size_t i = 0; 1 + i * width < text.size(); ++i)
        {
            const std::string digits = text.substr(1 + i * width, width);
            color[static_cast<int>(i)] = static_cast<float>(std::strtol((width == 1 ? digits + digits : digits).c_str(), nullptr, 16)) / 255.0f;
        }
        return color;
    }
    const std::string lower = Lower(text);
    if (lower.rfind("rgb", 0) != 0 || lower.back() != ')' || lower.find('(') == std::string::npos)
    {
        return std::nullopt;
    }
    const char *at = lower.c_str() + lower.find('(') + 1;
    int count = 0;
    while (count < 5)
    {
        while (*at == ' ' || *at == ',' || *at == '/' || *at == '\n') ++at;
        if (*at == ')')
        {
            break;
        }
        char *end = nullptr;
        double number = std::strtod(at, &end);
        if (end == at || count == 4)
        {
            return std::nullopt; // Such as a variable
        }
        const bool share = *end == '%';
        number = share ? number / 100.0 : count < 3 ? number / 255.0 : number;
        color[count++] = std::clamp(static_cast<float>(number), 0.0f, 1.0f);
        at = share ? end + 1 : end;
    }
    return count >= 3 ? std::make_optional(color) : std::nullopt;
}

std::string ColorText::Write(const glm::vec4 &color, const std::string &like)
{
    std::array<int, 3> parts{};
    for (int i = 0; i < 3; ++i)
    {
        parts[static_cast<size_t>(i)] = static_cast<int>(std::lround(std::clamp(color[i], 0.0f, 1.0f) * 255.0f));
    }
    const std::string lower = Lower(like);
    const double solid = std::round(std::clamp(color.w, 0.0f, 1.0f) * 100.0f) / 100.0;
    char text[64];
    if (solid >= 1.0 && lower.rfind("rgb", 0) != 0)
    {
        std::snprintf(text, sizeof(text), "#%02x%02x%02x", parts[0], parts[1], parts[2]);
        const bool capitals = std::any_of(like.begin(), like.end(), [](unsigned char c) { return c >= 'A' && c <= 'F'; });
        std::string written = text;
        if (capitals && like[0] == '#')
        {
            std::transform(written.begin(), written.end(), written.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        }
        return written;
    }
    const char *comma = lower.find(',') != std::string::npos && lower.find(", ") == std::string::npos ? "," : ", ";
    if (solid >= 1.0 && lower.rfind("rgba", 0) != 0)
    {
        std::snprintf(text, sizeof(text), "rgb(%d%s%d%s%d)", parts[0], comma, parts[1], comma, parts[2]);
        return text;
    }
    std::snprintf(text, sizeof(text), "rgba(%d%s%d%s%d%s%g)", parts[0], comma, parts[1], comma, parts[2], comma, solid);
    return text;
}

bool ColorText::IsColor(const std::string &part)
{
    static const std::set<std::string> others{
        "none", "hidden", "solid", "dashed", "dotted", "double", "groove", "ridge", "inset", "outset", "thin", "medium", "thick",
        "repeat", "no-repeat", "repeat-x", "repeat-y", "center", "left", "right", "top", "bottom", "cover", "contain", "auto",
        "fixed", "scroll", "local", "border-box", "padding-box", "content-box", "inherit", "initial", "unset"};
    const std::string lower = Lower(part);
    const bool isWord = !lower.empty() && std::all_of(lower.begin(), lower.end(), [](unsigned char c) { return std::isalpha(c) || c == '-'; });
    return IsHex(part) || lower.rfind("rgb", 0) == 0 || lower.rfind("hsl", 0) == 0 || (isWord && others.count(lower) == 0);
}

std::vector<std::string> ColorText::List(const std::string &css, size_t most)
{
    std::vector<std::pair<std::string, int>> found;
    for (size_t at = css.find_first_of("#r"); at != std::string::npos; at = css.find_first_of("#r", at + 1))
    {
        size_t end = at + 1;
        if (css[at] == '#')
        {
            while (end < css.size() && std::isalnum(static_cast<unsigned char>(css[end]))) ++end;
        }
        else if (css.compare(at, 3, "rgb") == 0)
        {
            end = std::min(css.find(')', at), css.size() - 1) + 1;
        }
        const std::string text = css.substr(at, end - at);
        const auto color = Read(text);
        if (!color)
        {
            continue;
        }
        const auto same = std::find_if(found.begin(), found.end(), [&](const auto &other) { return SameColor(*Read(other.first), *color); });
        if (same != found.end())
        {
            ++same->second;
        }
        else
        {
            found.emplace_back(text, 1);
        }
        at = end - 1;
    }
    std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    std::vector<std::string> colors;
    for (size_t i = 0; i < std::min(found.size(), most); ++i)
    {
        colors.push_back(found[i].first);
    }
    return colors;
}

glm::vec4 ColorText::ToHue(const glm::vec4 &color)
{
    const float most = std::max({color.r, color.g, color.b});
    const float range = most - std::min({color.r, color.g, color.b});
    float hue = 0.0f;
    if (range > 0.0f)
    {
        hue = most == color.r ? (color.g - color.b) / range : most == color.g ? 2.0f + (color.b - color.r) / range : 4.0f + (color.r - color.g) / range;
        hue = hue < 0.0f ? hue + 6.0f : hue;
    }
    return {hue / 6.0f, most > 0.0f ? range / most : 0.0f, most, color.a};
}

glm::vec4 ColorText::FromHue(const glm::vec4 &hue)
{
    const auto part = [&](float turn)
    {
        const float place = std::fmod(turn + hue.x * 6.0f, 6.0f);
        return hue.z - hue.z * hue.y * std::max(0.0f, std::min({place, 4.0f - place, 1.0f}));
    };
    return {part(5.0f), part(3.0f), part(1.0f), hue.w};
}
