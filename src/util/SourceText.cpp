/** @file SourceText.cpp Keeps the editor's unsaved versions of source files. */

#include "util/SourceText.h"

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace
{
    std::map<std::string, std::string> &Drafts()
    {
        static std::map<std::string, std::string> drafts;
        return drafts;
    }

    /// The same for every way to write one path
    std::string Key(const std::string &path)
    {
        return std::filesystem::path(path).lexically_normal().generic_string();
    }
}

std::string SourceText::Read(const std::string &path)
{
    if (const auto draft = Drafts().find(Key(path)); draft != Drafts().end())
    {
        return draft->second;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        throw std::runtime_error("There is no file " + path);
    }
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

void SourceText::SetDraft(const std::string &path, const std::string &text)
{
    Drafts()[Key(path)] = text;
}

void SourceText::ClearDraft(const std::string &path)
{
    Drafts().erase(Key(path));
}

bool SourceText::HasDraft(const std::string &path)
{
    return Drafts().count(Key(path)) != 0;
}
