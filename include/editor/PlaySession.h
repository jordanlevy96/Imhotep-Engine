/** @file PlaySession.h Selection and ownership for one launched game process. */
#pragma once

#include "util/ResourceFolders.h"

#include <string>
#include <yaml-cpp/yaml.h>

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

    /// Requires a selected config and a saved, clean scene; owns the launched child.
    bool Start(const std::string &scenePath, bool dirty, const std::string &executable,
               const std::string &workingDirectory);

    /// Shows why Play can't start, for something that only the editor knows.
    void Refuse(const std::string &reason) { m_status = "Play failed: " + reason; }

    void Poll(); // Reaps an exited child without blocking.
    void Stop(); // Terminates and reaps the child; safe to call repeatedly.

    bool IsRunning() const { return m_pid > 0; }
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
    std::string m_status = "Play Saved Scene runs the saved scene with the configuration above.";
    int m_pid = -1;
};
