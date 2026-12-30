/** @file ResourceFolders.cpp Looks files up in a game's folder, then in res/. No engine around it, so tools can use it too. */
#include "util/ResourceFolders.h"

#include <filesystem>
#include <set>

namespace fs = std::filesystem;

namespace
{
    std::string Join(const std::string &folder, const std::string &name)
    {
        return folder.empty() || folder.back() == '/' ? folder + name : folder + "/" + name;
    }

    /// Path of a file from a folder, or empty if it isn't inside. Both must be canonical.
    std::string Inside(const fs::path &folder, const fs::path &file)
    {
        const fs::path relative = file.lexically_relative(folder);
        return relative.empty() || *relative.begin() == ".." ? "" : relative.generic_string();
    }
}

ResourceFolders::ResourceFolders(const std::string &game, const std::string &engine)
{
    for (const std::string &folder : {game, engine})
    {
        if (!folder.empty())
        {
            m_folders.push_back(folder);
        }
    }
}

std::string ResourceFolders::Find(const std::string &name) const
{
    std::error_code error;
    for (const std::string &folder : m_folders)
    {
        if (fs::is_regular_file(Join(folder, name), error))
        {
            return Join(folder, name);
        }
    }
    return m_folders.empty() ? name : Join(m_folders.front(), name);
}

bool ResourceFolders::Has(const std::string &folder, const std::string &name, const std::string &extension) const
{
    const fs::path path(name);
    if (name.empty() || path.is_absolute() || path.extension() != extension)
    {
        return false;
    }
    for (const std::string &root : m_folders)
    {
        std::error_code error;
        const fs::path base = fs::canonical(Join(root, folder), error);
        const fs::path file = error ? fs::path() : fs::canonical(base / path, error);
        if (!error && fs::is_regular_file(file, error) && !Inside(base, file).empty())
        {
            return true;
        }
    }
    return false;
}

std::vector<std::string> ResourceFolders::List(const std::string &folder, const std::string &extension) const
{
    std::set<std::string> names;
    for (const std::string &root : m_folders)
    {
        std::error_code error;
        for (const auto &file : fs::directory_iterator(Join(root, folder), error))
        {
            if (file.path().extension() == extension)
            {
                names.insert(file.path().stem().string());
            }
        }
    }
    return {names.begin(), names.end()};
}

bool ResourceFolders::IsGame(const std::string &folder)
{
    std::error_code error;
    return !folder.empty() && fs::is_regular_file(Join(folder, GameConfig), error);
}

std::string ResourceFolders::GameAround(const std::string &path, const std::string &engine)
{
    std::error_code error;
    const fs::path place = fs::weakly_canonical(fs::absolute(path, error), error);
    const fs::path res = fs::weakly_canonical(fs::absolute(engine, error), error);
    if (path.empty() || place == res || !Inside(res, place).empty())
    {
        return "";
    }
    for (fs::path folder = place; ; folder = folder.parent_path())
    {
        if (IsGame(folder.string()))
        {
            return folder.generic_string();
        }
        if (folder == folder.parent_path())
        {
            return "";
        }
    }
}

std::string ResourceFolders::NameOf(const std::string &file) const
{
    std::error_code error;
    const fs::path place = fs::canonical(file, error);
    if (error || !fs::is_regular_file(place, error))
    {
        return "";
    }
    for (const std::string &folder : m_folders)
    {
        const std::string name = Inside(fs::canonical(folder, error), place);
        if (!name.empty() && fs::equivalent(Find(name), place, error))
        {
            return name;
        }
    }
    return "";
}
