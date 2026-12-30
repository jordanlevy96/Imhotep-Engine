/** @file ShaderSettings.cpp Finds the uniforms of a shader file that are marked as settings. */

#include "util/ShaderSettings.h"
#include "util/SourceText.h"

#include <cstdlib>
#include <filesystem>
#include <regex>
#include <sstream>
#include <stdexcept>

namespace
{
    /// The numbers of `0.5`, `true`, `vec3(1.0, 0.5, 0.2)` or `vec3(0.5)`. False for anything else, such as a sum.
    bool ReadStart(const std::string &text, ShaderSetting::Type type, std::vector<float> &numbers)
    {
        static const std::regex color(R"(\s*vec3\s*\(([^()]*)\)\s*)");
        static const std::regex number(R"(\s*([-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?)[fF]?\s*)");
        std::smatch match;
        std::string list = text;
        if (type == ShaderSetting::Type::Color)
        {
            if (!std::regex_match(text, match, color))
            {
                return false;
            }
            list = match[1];
        }
        for (size_t from = 0, comma = 0; comma != std::string::npos; from = comma + 1)
        {
            comma = list.find(',', from);
            const std::string part = list.substr(from, comma == std::string::npos ? comma : comma - from);
            if (type == ShaderSetting::Type::Switch && std::regex_match(part, match, std::regex(R"(\s*(true|false)\s*)")))
            {
                numbers.push_back(match[1] == "true" ? 1.0f : 0.0f);
            }
            else if (type != ShaderSetting::Type::Switch && std::regex_match(part, match, number))
            {
                numbers.push_back(std::strtof(match[1].str().c_str(), nullptr));
            }
            else
            {
                return false;
            }
        }
        if (type == ShaderSetting::Type::Color && numbers.size() == 1)
        {
            numbers.resize(3, numbers[0]);
        }
        return numbers.size() == (type == ShaderSetting::Type::Color ? 3u : 1u);
    }
}

std::vector<ShaderSetting> ShaderSetting::ReadFile(const std::string &path)
{
    static const std::regex marked(R"(^\s*uniform\b.*//\s*\{.*)");
    static const std::regex setting(R"(^\s*uniform\s+(float|int|bool|vec3)\s+(\w+)\s*=\s*([^;]+);\s*//\s*(\{.*\})\s*$)");

    std::istringstream file(SourceText::Read(path));
    std::vector<ShaderSetting> settings;
    std::string line;
    for (int number = 1; std::getline(file, line); ++number)
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (!std::regex_match(line, marked))
        {
            continue;
        }
        std::smatch match;
        std::vector<float> start;
        ShaderSetting found;
        if (std::regex_match(line, match, setting))
        {
            const std::string type = match[1];
            found.type = type == "vec3" ? Type::Color : type == "int" ? Type::Whole : type == "bool" ? Type::Switch : Type::Number;
            found.name = match[2];
            found.control = match[4];
            found.line = number;
        }
        if (found.name.empty() || !ReadStart(match[3], found.type, start))
        {
            throw std::runtime_error(std::filesystem::path(path).filename().string() + " line " + std::to_string(number) +
                                     ": write a setting as 'uniform float name = 1.0; // { label = \"Name\", min = 0, max = 2 }', "
                                     "with float, int, bool or vec3 and a plain start value");
        }
        if (found.type == Type::Color)
        {
            found.start = {{found.name + ".r", start[0]}, {found.name + ".g", start[1]}, {found.name + ".b", start[2]}};
        }
        else
        {
            found.start = {{found.name, start[0]}};
        }
        settings.push_back(std::move(found));
    }
    return settings;
}
