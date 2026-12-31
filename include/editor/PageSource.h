/** @file PageSource.h What the text of a UI page says: its elements, expressions and mistakes, each with its line. */
#pragma once

#include "util/CodeMistake.h"

#include <string>
#include <vector>

/**
 * @brief The HTML of a page as someone wrote it
 *
 * The engine's own parser (TemplateParser) makes something of any text and forgets the lines. This one finds what is
 * unfinished, so that the editor can say where, and keep the last whole page on screen meanwhile. It runs no Lua.
 */
struct PageSource
{
    struct Attribute
    {
        std::string name;
        std::string value;
        int line = 0;
        size_t at = 0;      ///< Of the value in the text, or 0 without one
        bool quoted = true; ///< The value is in quotes, so it can have spaces.
    };

    struct Element
    {
        std::string tag;
        int line = 0;
        int parent = -1;     ///< Place in elements, or -1
        size_t at = 0;            ///< Of its < in the text
        size_t attributesEnd = 0; ///< Where another attribute can go
        std::string comment; ///< The one right before it, or empty
        std::vector<Attribute> attributes;

        const Attribute *Find(const std::string &name) const;
    };

    /// Lua in the page: from {{ }} and from attributes such as v-if and :class
    struct Expression
    {
        std::string text;
        int line = 0;
        bool decides = false; ///< A v-if or :class: whether something shows, or how
    };

    std::vector<Element> elements; ///< In the order of the text
    std::vector<Expression> expressions;
    std::vector<Expression> handlers; ///< From @click and the like
    std::vector<CodeMistake> mistakes; ///< With any of these, the page would come out broken

    static PageSource Read(const std::string &html);
};

/** The style sheet of a page. */
struct StyleSource
{
    std::vector<CodeMistake> mistakes; ///< With any of these, everything after it would be lost
    std::vector<CodeMistake> warnings; ///< Lines that do nothing as they are

    static StyleSource Read(const std::string &css);

    /// The `z-index` that a rule for just this class sets, or 0
    static int LayerOf(const std::string &css, const std::string &className);
};
