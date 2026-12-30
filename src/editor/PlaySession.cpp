/** @file PlaySession.cpp Configuration validation and child-process lifecycle. */
#include "editor/PlaySession.h"
#include "editor/SceneDocument.h"
#include <filesystem>
#include <fstream>
#include <vector>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <stdexcept>
#include <chrono>
#include <thread>
#if defined(__APPLE__) || defined(__linux__)
#include <spawn.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
extern char **environ;
#endif

namespace fs = std::filesystem;
namespace
{
    std::string ResourceFile(const ResourceFolders &resources, const fs::path &name)
    {
        if (name.empty() || name.is_absolute())
        {
            throw std::runtime_error("Choose a resource-relative file path.");
        }
        const auto file = resources.Find(name.generic_string());
        fs::canonical(file); // Throws, with the path, for a file that isn't there.
        if (resources.NameOf(file).empty())
        {
            throw std::runtime_error("File must be inside the resource directory.");
        }
        return file;
    }
}

PlaySession::~PlaySession()
{
    Stop();
}

bool PlaySession::SelectConfig(const ResourceFolders &resources, const std::string &name)
{
    try
    {
        if (IsRunning())
        {
            throw std::runtime_error("Stop Play before changing configuration.");
        }
        if (resources.IsEmpty())
        {
            throw std::runtime_error("Resource directory is required.");
        }
        auto config = YAML::LoadFile(ResourceFile(resources, name));
        const auto game = config["game"];
        if (!game.IsMap() || !config["window"].IsMap())
        {
            throw std::runtime_error("Configuration requires game and window maps.");
        }
        // Validate HUD references without running its Lua state or changing source files.
        for (const auto *key : {"htmlPath", "cssPath", "luaStatePath"})
        {
            ResourceFile(resources, game[key].as<std::string>());
        }
        if (game["templateName"].as<std::string>().empty())
        {
            throw std::runtime_error("Configuration requires a template name.");
        }
        m_config = YAML::Clone(config);
        m_resources = resources;
        m_configPath = name;
        m_status = "Configuration selected: " + name;
        return true;
    }
    catch (const std::exception &error)
    {
        m_status = error.what();
        return false;
    }
}

bool PlaySession::Start(const std::string &scenePath, bool dirty, const std::string &executable,
                        const std::string &workingDirectory)
{
    try
    {
        Poll();
        if (IsRunning())
        {
            throw std::runtime_error("Play is already running.");
        }
        if (dirty || scenePath.empty())
        {
            throw std::runtime_error("Save the authored scene before Play.");
        }
        if (m_configPath.empty())
        {
            throw std::runtime_error("Select an existing game configuration first.");
        }
        // Revalidate references in case files changed since selection.
        if (!SelectConfig(m_resources, m_configPath))
        {
            return false;
        }
        const auto cwd = fs::canonical(workingDirectory);
        const auto &folders = m_resources.GetFolders();
        if (fs::canonical(cwd / "../res") != fs::canonical(folders.back()))
        {
            throw std::runtime_error("Play must run from this project's build directory.");
        }
        const auto scene = fs::canonical(scenePath);
        const auto sceneName = m_resources.NameOf(scene.string());
        if (sceneName.empty())
        {
            throw std::runtime_error("Save the scene in its game's folder or in the engine's res/ to play it.");
        }
        SceneDocument document;
        if (!document.Load(scene.string()))
        {
            throw std::runtime_error(document.GetError());
        }
        const auto binary = fs::canonical(executable);
#if defined(__APPLE__) || defined(__linux__)
        // Reserve a unique output directory atomically; never overwrite authored files.
        std::string directory = (cwd / ".editor-play-XXXXXX").string();
        std::vector<char> buffer(directory.begin(), directory.end());
        buffer.push_back('\0');
        if (!mkdtemp(buffer.data()))
        {
            throw std::runtime_error(std::strerror(errno));
        }
        directory = buffer.data();
        auto config = YAML::Clone(m_config);
        config["game"]["scenePath"] = sceneName;
        config["game"]["logPath"] = "editor-play-" + fs::path(directory).filename().string() + ".log";
        const auto configPath = (fs::path(directory) / "settings.yaml").string();
        m_logPath = (fs::path(directory) / "output.log").string();
        std::ofstream output(configPath);
        output << config;
        output.close();
        if (!output)
        {
            throw std::runtime_error("Cannot write the Play configuration.");
        }
        std::vector<std::string> environment;
        for (char **entry = environ; *entry; ++entry)
        {
            if (std::strncmp(*entry, "USER_SETTINGS_PATH=", 19) != 0)
            {
                environment.emplace_back(*entry);
            }
        }
        std::vector<char *> env;
        for (auto &entry : environment) env.push_back(entry.data());
        env.push_back(nullptr);
        std::vector<std::string> arguments = {binary.string(), "--config", configPath};
        if (folders.size() > 1)
        {
            arguments.insert(arguments.end(), {"--game", fs::canonical(folders.front()).string()});
        }
        std::vector<char *> argv;
        for (auto &argument : arguments) argv.push_back(argument.data());
        argv.push_back(nullptr);
        posix_spawn_file_actions_t actions;
        int result = posix_spawn_file_actions_init(&actions);
        if (result != 0) throw std::runtime_error(std::strerror(result));
        result = posix_spawn_file_actions_addchdir_np(&actions, cwd.c_str());
        if (result == 0) result = posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, m_logPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (result == 0) result = posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);
        pid_t pid = -1;
        if (result == 0) result = posix_spawn(&pid, argv[0], &actions, nullptr, argv.data(), env.data());
        posix_spawn_file_actions_destroy(&actions);
        if (result != 0) throw std::runtime_error(std::strerror(result));
        m_pid = pid;
        m_status = "Runtime launched; output: " + m_logPath;
        return true;
#else
        throw std::runtime_error("Separate-process Play is currently supported on macOS and Linux.");
#endif
    }
    catch (const std::exception &error)
    {
        m_status = std::string("Play failed: ") + error.what();
        return false;
    }
}

void PlaySession::Poll()
{
#if defined(__APPLE__) || defined(__linux__)
    if (!IsRunning()) return;
    int status = 0;
    const auto result = waitpid(m_pid, &status, WNOHANG);
    if (result == m_pid)
    {
        m_pid = -1;
        m_status = WIFEXITED(status) ? "Runtime exited with code " + std::to_string(WEXITSTATUS(status))
                                   : "Runtime ended by signal " + std::to_string(WTERMSIG(status));
        m_status += "; output: " + m_logPath;
    }
    else if (result < 0 && errno == ECHILD)
    {
        m_pid = -1;
        m_status = "Runtime is no longer owned by the Editor.";
    }
#endif
}

void PlaySession::Stop()
{
#if defined(__APPLE__) || defined(__linux__)
    Poll();
    if (!IsRunning()) return;
    // Only signal our unreaped child, never a process name or a selected external PID.
    kill(m_pid, SIGTERM);
    for (int attempt = 0; attempt < 50 && IsRunning(); ++attempt)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        Poll();
    }
    if (IsRunning())
    {
        kill(m_pid, SIGKILL);
        int status = 0;
        while (waitpid(m_pid, &status, 0) < 0 && errno == EINTR) {}
        m_pid = -1;
    }
    m_status = "Play stopped; output: " + m_logPath;
#endif
}
