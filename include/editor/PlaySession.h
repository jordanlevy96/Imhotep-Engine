/** @file PlaySession.h Selection and ownership for one launched game process. */
#pragma once

#include "util/ResourceFolders.h"

#include <map>
#include <optional>
#include <string>
#include <yaml-cpp/yaml.h>

class ViewLink;

/** What to play, and where it shows */
struct PlayRequest
{
    std::string scenePath;                ///< File of the scene. A new one has none.
    std::optional<std::string> sceneText; ///< The scene as it is now. Without it, the file counts.
    std::map<std::string, std::string> drafts; ///< Unsaved text of other files, by path (SourceText)
    std::string executable;
    std::string workingDirectory;
    const ViewLink *view = nullptr; ///< An open one, whose other end the game gets. Without it, the game has a window.
};

/** Owns the selected game configuration and at most one child process. */
class PlaySession
{
public:
    PlaySession() = default;
    ~PlaySession();

    PlaySession(const PlaySession &) = delete;
    PlaySession &operator=(const PlaySession &) = delete;

    /// @param resources The game's folder, if it has its own, and then the engine's res/
    /// Failure preserves the current selection and updates GetStatus().
    bool SelectConfig(const ResourceFolders &resources, const std::string &name);

    /// Requires a selected config; owns the launched child. Unsaved text reaches the game without touching its files.
    bool Start(const PlayRequest &request);

    /// Shows why Play can't start, for something that only the editor knows.
    void Refuse(const std::string &reason) { m_status = "Play failed: " + reason; }

    void Poll(); // Reaps an exited child without blocking.
    void Stop(); // Terminates and reaps the child; safe to call repeatedly.

    bool IsRunning() const { return m_pid > 0; }
    /// The last game ended by itself in another way than by closing: with an error, or in a crash.
    bool HasFailed() const { return m_failed; }
    const std::string &GetStatus() const { return m_status; }
    /// Whether this is what SelectConfig() last accepted.
    bool IsSelected(const ResourceFolders &resources, const std::string &name) const
    {
        return !name.empty() && name == m_configPath && resources == m_resources;
    }
    /// Name of the selected configuration in its resources.
    const std::string &GetConfigPath() const { return m_configPath; }
    /// Empty before the first launch.
    const std::string &GetLogPath() const { return m_logPath; }

private:
    YAML::Node m_config;
    ResourceFolders m_resources;
    std::string m_configPath;
    std::string m_logPath;
    std::string m_status = "Play runs the scene as it is here, with the configuration above.";
    std::string m_directory; ///< Of the last launch, with its settings and output
    int m_pid = -1;
    bool m_failed = false;
};
