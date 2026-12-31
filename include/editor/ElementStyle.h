/** @file ElementStyle.h What sets the look of one element of a page, and changing it in the page's own code. */
#pragma once

#include "editor/PageCode.h"
#include "editor/PageElements.h"
#include "editor/SettingControl.h"

#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

/**
 * @brief Finds the declaration that counts for each property, and writes new values where the old one is
 *
 * A value that a rule has already changes there. A new one goes to the element's own rule, or to its style attribute
 * when it has none. Shorthands stay shorthands: dragging the left side of `padding: 18px 60px` gives
 * `padding: 18px 60px 18px 75px`. No window, no files.
 */
class ElementStyle
{
public:
    static constexpr int Attribute = -1; ///< For the element's style attribute, where a place in PageCode::rules is asked

    using Values = std::vector<std::pair<std::string, std::optional<std::string>>>; ///< Without a value: take it out

    /// The page's texts after a change
    struct Edit
    {
        PageCode code;
        bool atHtml = false; ///< Where the last change is
        size_t at = 0;
    };

    /**
     * @param element Place in page.elements. Its rules and source must fit @p code.
     * @param onlyThis Write everything into the element's style attribute.
     */
    ElementStyle(const PageCode &code, const PageElements &page, int element, bool onlyThis = false);

    /// Everything about it that can be set, with its value in CSS pixels
    std::vector<EditorSetting> GetSettings() const;

    /// A length in CSS pixels, as it is drawn: `width`, `padding-left`, `font-size`
    double Measure(const std::string &key) const;

    /// Whether something in the page's code sets a property
    bool Sets(const std::string &name) const { return Find({name}).has_value(); }

    /// Changes one or more settings. Empty with an error if the code doesn't let one be changed.
    std::optional<Edit> Set(const Values &values, std::string &error) const;

    /// The rule for values that nothing sets yet, or Attribute
    int GetOwnRule() const;

    /// Where in the code to look for this element's look: its own rule, or its tag
    std::pair<bool, size_t> GetPlace() const; ///< Whether that is in the HTML, and where

    /// The tag with its id or classes, as in `div.start-button`
    static std::string NameOf(const PageSource::Element &element);

private:
    struct Found
    {
        StyleDeclaration declaration;
        int rule = Attribute;
    };

    /// The strongest declaration of any of these
    std::optional<Found> Find(const std::vector<std::string> &names) const;
    /// The strongest border, or else one of a single side. @p part is `width` or `color`.
    std::optional<Found> FindBorder(const std::string &part) const;
    std::string GetColor(const std::string &key) const;
    bool WriteColor(const std::string &key, const std::string &color, std::string &error);
    std::optional<StyleRule> GetAttribute() const;
    double Measure(const PageElement &element, const std::string &key) const;
    bool IsBold() const;

    /// One change, on m_code
    bool Write(const std::string &key, const std::optional<std::string> &value, std::string &error);
    bool Put(const std::optional<Found> &found, const std::string &name, const std::string &value, std::string &error);
    void Replace(bool inHtml, const std::string &text, size_t at);

    PageCode m_code;
    const PageElements &m_page;
    int m_element;
    bool m_onlyThis;
    bool m_atHtml = false;
    size_t m_at = 0;
};
