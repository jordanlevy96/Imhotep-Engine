/** @file ShaderMistakes.cpp Finds the lines in the messages of graphics drivers. */

#include "util/ShaderMistakes.h"

#include <cstdlib>
#include <regex>
#include <sstream>

std::vector<ShaderMistake> ShaderMistake::Read(const std::string &message)
{
    static const std::regex mesa(R"((\d+):(\d+)\(\d+\): (\w+): (.*))");
    static const std::regex apple(R"((ERROR|WARNING): (\d+):(\d+): (.*))");
    static const std::regex nvidia(R"((\d+)\((\d+)\) ?: (\w+)(?: \w+)?: (.*))");
    static const std::regex ours(R"(\bline (\d+): (.*))");

    std::vector<ShaderMistake> mistakes;
    std::istringstream lines(message);
    for (std::string line; std::getline(lines, line);)
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        std::smatch found;
        std::string source = "0", number, kind = "error", text;
        if (std::regex_search(line, found, apple))
        {
            kind = found[1];
            source = found[2];
            number = found[3];
            text = found[4];
        }
        else if (std::regex_search(line, found, mesa) || std::regex_search(line, found, nvidia))
        {
            source = found[1];
            number = found[2];
            kind = found[3];
            text = found[4];
        }
        else if (std::regex_search(line, found, ours))
        {
            number = found[1];
            text = found[2];
        }
        if (text.empty() || kind == "WARNING" || kind == "warning")
        {
            continue;
        }
        if (text.find("syntax error") != std::string::npos)
        {
            text += " (often a missing ; at the end of the line above)";
        }
        ShaderMistake mistake{std::atoi(number.c_str()), text};
        if (source != "0")
        {
            mistake.line = std::atoi(source.c_str());
            mistake.text = "in the included file, line " + number + ": " + text;
        }
        mistakes.push_back(std::move(mistake));
    }
    if (mistakes.empty() && !message.empty())
    {
        mistakes.push_back({0, message});
    }
    return mistakes;
}
