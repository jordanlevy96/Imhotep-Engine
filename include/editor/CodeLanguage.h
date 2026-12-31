/** @file CodeLanguage.h What the code panel knows about each kind of file: colors, comments and notes on its words. */
#pragma once

#include "editor/CodeBox.h"

#include <string>

struct CodeLanguage
{
    CodeBox::Colors colors;
    std::string comment;
    std::string commentEnd; ///< Empty where a comment ends with its line
    int indent = 4;
    bool dashes = false;    ///< A - is a part of names, as in font-size
    std::string notes;      ///< File in the resources with what its words mean, or empty
    std::string start;      ///< Where the work is done in such a file: its first line with this shows first

    /// By the end of the file's name. A file that is none of these gets no colors.
    static const CodeLanguage &Of(const std::string &path);
};

// The letters that CodeBox::Colors gives: c comment, d instruction to the engine, k name of a part, t name of a
// property, n value, f Lua or a function
std::string ColorHtml(const std::string &text);
std::string ColorCss(const std::string &text);
std::string ColorLua(const std::string &text);
std::string ColorYaml(const std::string &text);
