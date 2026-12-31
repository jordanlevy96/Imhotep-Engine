/** @file StyleText.h Finds rules and declarations in CSS as someone wrote it, and changes one without touching the rest. */
#pragma once

#include <optional>
#include <string>
#include <vector>

/// `name: value;` with its places in the text
struct StyleDeclaration
{
    std::string name; ///< In small letters
    std::string value;
    bool important = false;
    size_t start = 0; ///< Of the name
    size_t valueStart = 0;
    size_t valueEnd = 0;
    size_t end = 0; ///< After its ; if it has one
};

/// `selector { ... }`, or the text of a style attribute, which has no selector
struct StyleRule
{
    std::string selector;
    std::string media;  ///< Of the @media around it, or empty
    size_t start = 0;   ///< Of the selector
    size_t inside = 0;  ///< After its {
    size_t end = 0;     ///< Of its }
    std::vector<StyleDeclaration> declarations;
};

namespace StyleText
{
    /// Rules for elements, in order. The text must be whole: see StyleSource. @font-face and the like are left out.
    std::vector<StyleRule> ReadRules(const std::string &text, size_t from = 0, size_t to = std::string::npos);

    /// A style attribute: the part of an HTML text between its quotes
    StyleRule ReadAttribute(const std::string &text, size_t from, size_t to);

    /// The text with this declaration's value changed. An !important stays.
    std::string Change(const std::string &text, const StyleDeclaration &declaration, const std::string &value);

    /// The text with one more declaration at the end of a rule, laid out like those before it
    std::string Add(const std::string &text, const StyleRule &rule, const std::string &name, const std::string &value);

    /// The text without this declaration, and without its line if nothing else is on it
    std::string Remove(const std::string &text, const StyleDeclaration &declaration);

    /// Parts of a value between spaces: `rgba(0, 0, 0, 0.5) solid` has two.
    std::vector<std::string> Split(const std::string &value);

    /// Parts of a selector list between commas
    std::vector<std::string> SplitSelectors(const std::string &selector);

    /// The class, id and tag names in the last part of a selector, as in `.menu .button`: what the element itself needs
    std::vector<std::string> NamesOfTarget(const std::string &selector);
}

/// A number with its unit, as in `12px` or `50%`
struct StyleLength
{
    double number = 0.0;
    std::string unit;

    static std::optional<StyleLength> Read(const std::string &text);
    /// With at most two digits after the point
    static std::string Write(double number, const std::string &unit = "px");
};
