/** @file PageCode.cpp Puts the rules of a page in order and finds places in its texts. */
#include "editor/PageCode.h"

#include <algorithm>
#include <sstream>

PageCode PageCode::Read(const std::string &html, const std::string &css)
{
    PageCode code;
    code.html = html;
    code.css = css;
    code.page = PageSource::Read(html);

    // The engine puts the style file at this comment, or else at the end of the head.
    size_t sheet = html.find("<!-- CSS_PLACEHOLDER -->");
    sheet = sheet == std::string::npos ? html.find("</head>") : sheet;
    const auto add = [&code](const std::vector<StyleRule> &rules, bool inHtml)
    {
        for (const StyleRule &rule : rules)
        {
            code.rules.push_back({rule, inHtml});
        }
    };
    bool added = false;
    for (const auto &element : code.page.elements)
    {
        if (element.tag != "style")
        {
            continue;
        }
        if (!added && element.at > sheet)
        {
            add(StyleText::ReadRules(css), false);
            added = true;
        }
        const size_t from = html.find('>', element.attributesEnd);
        if (from != std::string::npos)
        {
            add(StyleText::ReadRules(html, from + 1, html.find("</style", from)), true);
        }
    }
    if (!added)
    {
        add(StyleText::ReadRules(css), false);
    }
    return code;
}

const PageSource::Element *PageCode::FindElement(size_t at) const
{
    const auto found = std::find_if(page.elements.begin(), page.elements.end(),
                                    [at](const PageSource::Element &element) { return element.at == at; });
    return found != page.elements.end() ? &*found : nullptr;
}

int PageCode::CountUsers(const std::string &selector) const
{
    std::vector<std::vector<std::string>> choices;
    for (const auto &part : StyleText::SplitSelectors(selector))
    {
        choices.push_back(StyleText::NamesOfTarget(part));
    }
    return static_cast<int>(std::count_if(page.elements.begin(), page.elements.end(), [&](const PageSource::Element &element)
    {
        const auto has = [&element](const std::string &name)
        {
            if (name[0] != '.' && name[0] != '#')
            {
                return element.tag == name;
            }
            const auto *attribute = element.Find(name[0] == '.' ? "class" : "id");
            std::istringstream words(attribute ? attribute->value : "");
            for (std::string word; words >> word;)
            {
                if (word == name.substr(1))
                {
                    return true;
                }
            }
            return false;
        };
        return std::any_of(choices.begin(), choices.end(), [&](const std::vector<std::string> &names)
                           { return std::all_of(names.begin(), names.end(), has); });
    }));
}

size_t PageCode::FromTemplate(const std::string &page, size_t at) const
{
    const auto returns = [&page](size_t to) { return static_cast<size_t>(std::count(page.begin(), page.begin() + static_cast<long>(to), '\r')); };
    at = std::min(at, page.size());
    const size_t plain = at - returns(at);
    // What comes before the CSS is the same in both, and so is what comes after it.
    size_t same = 0;
    for (size_t i = 0; i < page.size() && same < html.size(); ++i)
    {
        if (page[i] == '\r')
        {
            continue;
        }
        if (page[i] != html[same])
        {
            break;
        }
        ++same;
    }
    const size_t size = page.size() - returns(page.size());
    return plain < same || size < html.size() ? plain : plain - (size - html.size());
}

size_t PageCode::Follow(const std::string &before, const std::string &after, size_t at)
{
    // It is where it was, or as far from the end as it was: wherever more of what comes behind it is the same.
    const auto same = [&](size_t place)
    {
        size_t count = 0;
        while (at + count < before.size() && place + count < after.size() && before[at + count] == after[place + count]) ++count;
        return count;
    };
    const size_t moved = at + after.size() - before.size();
    return moved <= after.size() && same(moved) > same(at) ? moved : at;
}

int PageCode::LineOf(const std::string &text, size_t at)
{
    return static_cast<int>(std::count(text.begin(), text.begin() + static_cast<long>(std::min(at, text.size())), '\n')) + 1;
}
