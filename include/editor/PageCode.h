/** @file PageCode.h The HTML and CSS of a page with their parts, for going from the picture to the code. */
#pragma once

#include "editor/PageSource.h"
#include "editor/StyleText.h"

#include <string>
#include <vector>

struct PageCode
{
    struct Rule : StyleRule
    {
        bool inHtml = false; ///< From a <style> in the page, not from its style file
    };

    std::string html; ///< Without carriage returns, as is the CSS
    std::string css;
    PageSource page;
    std::vector<Rule> rules; ///< In the order in which they count

    static PageCode Read(const std::string &html, const std::string &css);

    /// The element whose tag starts at this place in the HTML, or null
    const PageSource::Element *FindElement(size_t at) const;

    /// How many tags in the HTML could follow a rule, going by the names in its selector. Also those that don't show now.
    int CountUsers(const std::string &selector) const;

    /**
     * @brief Turns a place in the template, which is the HTML with the CSS put in, into one in the HTML
     * @param page The template (ReactiveUI::LoadTemplateFromFiles)
     */
    size_t FromTemplate(const std::string &page, size_t at) const;

    /// Where a place in a text is after a change somewhere in that text
    static size_t Follow(const std::string &before, const std::string &after, size_t at);

    static int LineOf(const std::string &text, size_t at);
};
