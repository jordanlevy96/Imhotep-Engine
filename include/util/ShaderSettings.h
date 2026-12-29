/**
 * @file ShaderSettings.h
 * @brief The settings a shader file offers. No OpenGL, so tools and the scene check can read them too.
 */

#pragma once

#include <map>
#include <string>
#include <vector>

/**
 * @brief One `uniform` line that ends in a comment with braces
 *
 * @code
 * uniform float curve = 0.15; // { label = "Curved glass", min = 0, max = 0.5 }
 * @endcode
 *
 * The uniform gives the name, the type and the start value. The braces hold the rest of a `controls` line as Lua
 * scripts write it (docs/architecture/API_CONTRACTS.md, Script settings), which only the editor reads.
 */
struct ShaderSetting
{
    enum class Type
    {
        Number,
        Whole,  ///< int
        Switch, ///< bool, 0 or 1
        Color   ///< vec3
    };

    std::string name; ///< The uniform
    Type type = Type::Number;
    /// Value by key, as scene files name it: `curve`, or `tint.r`, `tint.g` and `tint.b` for a color
    std::map<std::string, float> start;
    std::string control; ///< The braces and what is in them
    int line = 0;        ///< In the file, from 1

    /// Every setting of a shader file. Throws std::runtime_error, with file and line, for one it can't use.
    static std::vector<ShaderSetting> ReadFile(const std::string &path);
};
