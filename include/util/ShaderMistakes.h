/** @file ShaderMistakes.h Which line of a shader file an error is about. */
#pragma once

#include <string>
#include <vector>

/** One thing that is wrong in a shader file. */
struct ShaderMistake
{
    int line = 0; ///< In the file, from 1. 0 if the error names none.
    std::string text;

    /**
     * @brief Read what a graphics driver, Shader or ShaderSetting says about a shader
     *
     * Every driver words its messages in its own way: `0:14(19): error: ...` (Mesa), `ERROR: 0:14: ...` (macOS, AMD,
     * Intel) and `0(14) : error C1008: ...` (NVIDIA). The first number is 0 for the file itself. Shader numbers an
     * included file by the line of its `#include`, so a mistake in there is shown on that line.
     *
     * @return In the order of the message, without warnings. All of it as one, if no line is named.
     */
    static std::vector<ShaderMistake> Read(const std::string &message);
};
