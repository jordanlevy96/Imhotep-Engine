/** @file ResourceFolders.h Where a game's files are looked up: in its own folder first, then in the engine's res/. */
#pragma once

#include <string>
#include <vector>

/**
 * @brief The folders that names such as `scenes/Main.yaml` or `shaders/Lighting.shader` are looked up in
 *
 * A game can live in a folder of its own, anywhere. That folder is laid out like res/ and holds conf/settings.yaml, which
 * makes it a game's folder. A file there goes before one of the same name in res/; everything else comes from res/.
 * Without a game folder there is only res/.
 */
class ResourceFolders
{
public:
    static constexpr const char *GameConfig = "conf/settings.yaml";

    ResourceFolders() = default;
    /// Not explicit, so that a plain path to res/ still does.
    ResourceFolders(const std::string &engine) : ResourceFolders("", engine) {}
    ResourceFolders(const char *engine) : ResourceFolders("", engine) {}
    /// @param game The game's own folder, or empty
    ResourceFolders(const std::string &game, const std::string &engine);

    bool IsEmpty() const { return m_folders.empty(); }
    /// In the order they are looked in
    const std::vector<std::string> &GetFolders() const { return m_folders; }
    bool operator==(const ResourceFolders &other) const { return m_folders == other.m_folders; }
    bool operator!=(const ResourceFolders &other) const { return !(*this == other); }

    /// Path of a file. If no folder has it, its path in the first one, for the error message.
    std::string Find(const std::string &name) const;

    /// Whether @p folder/@p name is an existing file of this type that doesn't lead out of @p folder.
    bool Has(const std::string &folder, const std::string &name, const std::string &extension) const;

    /// Names without their extension of the files of one type in @p folder, sorted, each once.
    std::vector<std::string> List(const std::string &folder, const std::string &extension) const;

    static bool IsGame(const std::string &folder);

    /// Absolute path of the game folder that this path is or is in, or empty. What is in the engine's res/ is in none.
    static std::string GameAround(const std::string &path, const std::string &engine);

    /// Name of a file in one of the folders, as Find() takes it. Empty if Find() would give another file.
    std::string NameOf(const std::string &file) const;

private:
    std::vector<std::string> m_folders;
};
