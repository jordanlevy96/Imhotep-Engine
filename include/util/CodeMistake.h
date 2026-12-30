/** @file CodeMistake.h One thing that is wrong in a source file, and on which line. */
#pragma once

#include <string>

struct CodeMistake
{
    int line = 0; ///< From 1, or 0 if it is not known
    std::string text;
};
