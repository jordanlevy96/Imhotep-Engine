/** @file PageElements.cpp Reads elements from litehtml's document. */
#include "editor/PageElements.h"

#include "systems/TemplateParser.h"

#include <litehtml.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <optional>

namespace
{
    struct Selector
    {
        size_t rule = 0;
        litehtml::css_selector selector;
        std::uint32_t weight = 0;
    };

    class Reader
    {
    public:
        Reader(const std::shared_ptr<litehtml::document> &document, const std::vector<StyleRule> &rules, PageElements &page)
            : m_page(page)
        {
            litehtml::media_features media;
            document->container()->get_media_features(media);
            page.size = {media.width, media.height};
            for (size_t i = 0; i < rules.size(); ++i)
            {
                if (!rules[i].media.empty() && !litehtml::parse_media_query_list(rules[i].media, document).check(media))
                {
                    continue;
                }
                for (const auto &text : StyleText::SplitSelectors(rules[i].selector))
                {
                    Selector found;
                    found.rule = i;
                    if (found.selector.parse(text, document->mode()))
                    {
                        found.selector.calc_specificity();
                        const auto &by = found.selector.m_specificity;
                        found.weight = static_cast<std::uint32_t>(((by.a * 128 + by.b) * 256 + by.c) * 256 + by.d);
                        m_selectors.push_back(std::move(found));
                    }
                }
            }
        }

        void Add(const litehtml::element::ptr &element, int parent, const std::vector<int> &layer, const PageBox &clip)
        {
            const auto &css = element->css();
            if (element->is_text() || element->is_comment() || css.get_display() == litehtml::display_none)
            {
                return;
            }
            const int order = ++m_order;
            int self = parent;
            std::vector<int> above = layer;
            PageBox inside = clip;
            const char *mark = element->get_attr(TemplateParser::SourceMark);
            const PageElement read = Read(element, parent, clip);
            if (element->is_positioned())
            {
                above.insert(above.end(), {css.get_z_index(), 1, order});
            }
            if (css.get_overflow() != litehtml::overflow_visible)
            {
                inside = Overlap(clip, read.box.Grow(read.border, -1.0f));
            }
            if (mark && element->parent() && css.get_visibility() == litehtml::visibility_visible)
            {
                PageElement found = read;
                found.source = static_cast<size_t>(std::strtoull(mark, nullptr, 10));
                found.copy = m_copies[found.source]++;
                found.layer = above;
                if (!element->is_positioned())
                {
                    found.layer.insert(found.layer.end(), {0, 0, order});
                }
                self = static_cast<int>(m_page.elements.size());
                m_page.elements.push_back(std::move(found));
            }
            for (const auto &child : element->children())
            {
                Add(child, self, above, inside);
            }
        }

    private:
        static PageBox Overlap(const PageBox &a, const PageBox &b)
        {
            const glm::vec2 at = glm::max(a.at, b.at);
            return {at, glm::max(glm::min(a.GetEnd(), b.GetEnd()) - at, glm::vec2(0.0f))};
        }

        static glm::vec4 ToColor(const litehtml::web_color &color)
        {
            return glm::vec4(color.red, color.green, color.blue, color.alpha) / 255.0f;
        }

        PageElement Read(const litehtml::element::ptr &element, int parent, const PageBox &clip) const
        {
            const auto &css = element->css();
            const PageElement *around = parent >= 0 ? &m_page.elements[static_cast<size_t>(parent)] : nullptr;
            const float room = around ? around->GetContent().size.x : m_page.size.x;
            // Units that litehtml didn't turn into pixels count as nothing when it draws.
            const auto pixels = [room](const litehtml::css_length &length)
            {
                return length.units() == litehtml::css_units_percentage ? length.val() * room / 100.0f
                       : length.units() == litehtml::css_units_px || length.units() == litehtml::css_units_none ? length.val() : 0.0f;
            };
            const auto sides = [&](const auto &of, const auto &read)
            {
                return BoxSides{read(of.top), read(of.right), read(of.bottom), read(of.left)};
            };

            PageElement found;
            found.parent = parent;
            const auto &borders = css.get_borders();
            found.border = sides(borders, [&](const litehtml::css_border &side)
                                 { return side.style == litehtml::border_style_none || side.style == litehtml::border_style_hidden ? 0.0f : pixels(side.width); });
            found.padding = sides(css.get_padding(), pixels);
            found.margin = sides(css.get_margins(), pixels);
            const auto place = element->get_placement(); // Of what is inside its padding
            found.box = PageBox{{place.x, place.y}, {place.width, place.height}}.Grow(found.padding).Grow(found.border);
            found.seen = Overlap(clip, found.box);

            found.fontSize = css.get_font_size();
            const auto align = css.get_text_align();
            found.align = align == litehtml::text_align_center ? "center" : align == litehtml::text_align_right ? "right"
                          : align == litehtml::text_align_justify ? "justify" : "left";
            found.color = ToColor(css.get_color());
            found.background = ToColor(css.get_bg().m_color);
            for (const auto *side : {&borders.left, &borders.bottom, &borders.right, &borders.top})
            {
                found.borderColor = pixels(side->width) > 0.0f ? ToColor(side->color) : found.borderColor;
            }
            found.radius = pixels(borders.radius.top_left_x);

            const auto display = css.get_display();
            found.isInline = display == litehtml::display_inline;
            found.isPlaced = css.get_position() == litehtml::element_position_absolute || css.get_position() == litehtml::element_position_fixed;
            found.borderBox = css.get_box_sizing() == litehtml::box_sizing_border_box;
            const float taken = found.box.size.x + found.margin.left + found.margin.right;
            found.fillsParent = !found.isInline && room > 0.0f && taken > room - 1.0f;

            for (const Selector &selector : m_selectors)
            {
                const int match = element->select(selector.selector, true);
                if (match == litehtml::select_no_match || (match & (litehtml::select_match_with_before | litehtml::select_match_with_after)))
                {
                    continue;
                }
                if (!found.rules.empty() && found.rules.back().first == selector.rule)
                {
                    found.rules.back().second = std::max(found.rules.back().second, selector.weight);
                }
                else
                {
                    found.rules.emplace_back(selector.rule, selector.weight);
                }
            }
            return found;
        }

        PageElements &m_page;
        std::vector<Selector> m_selectors;
        std::map<size_t, int> m_copies; ///< So far, by source
        int m_order = 0;
    };
}

PageElements PageElements::Read(const std::shared_ptr<litehtml::document> &document, const std::vector<StyleRule> &rules)
{
    PageElements page;
    if (document && document->root())
    {
        Reader reader(document, rules, page);
        reader.Add(document->root(), -1, {}, {{0.0f, 0.0f}, page.size});
    }
    return page;
}

int PageElements::FindAt(const glm::vec2 &place) const
{
    int best = -1;
    for (size_t i = 0; i < elements.size(); ++i)
    {
        if (elements[i].seen.Contains(place) && (best < 0 || !(elements[i].layer < elements[static_cast<size_t>(best)].layer)))
        {
            best = static_cast<int>(i);
        }
    }
    return best;
}

int PageElements::Find(size_t source, int copy) const
{
    const auto found = std::find_if(elements.begin(), elements.end(),
                                    [&](const PageElement &element) { return element.source == source && element.copy == copy; });
    return found != elements.end() ? static_cast<int>(found - elements.begin()) : -1;
}

int PageElements::CountFrom(size_t source) const
{
    return static_cast<int>(std::count_if(elements.begin(), elements.end(),
                                          [&](const PageElement &element) { return element.source == source; }));
}
