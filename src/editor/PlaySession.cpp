/** @file PlaySession.cpp Configuration validation and child-process lifecycle. */
#include "editor/PlaySession.h"
#include "editor/SceneDocument.h"
#include "util/SourceText.h"
#include "util/ViewLink.h"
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

namespace
{
    /// Name for a scene that has no file in the resources. Nothing is written there.
    constexpr const char *kUnsavedScene = "scenes/not-saved-yet.yaml";
    /// Where the game finds its ends of the ViewLink
    constexpr int kViewMemory = 3;
    constexpr int kViewSocket = 4;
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

bool PlaySession::Start(const PlayRequest &request)
{
    try
    {
        Poll();
        if (IsRunning())
        {
            throw std::runtime_error("Play is already running.");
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
        const auto cwd = fs::canonical(request.workingDirectory);
        const auto &folders = m_resources.GetFolders();
        if (fs::canonical(cwd / "../res") != fs::canonical(folders.back()))
        {
            throw std::runtime_error("Play must run from this project's build directory.");
        }
        auto drafts = request.drafts;
        auto sceneName = request.scenePath.empty() ? "" : m_resources.NameOf(request.scenePath);
        if (!request.sceneText)
        {
            SceneDocument document;
            if (!document.Load(request.scenePath))
            {
                throw std::runtime_error(document.GetError());
            }
        }
        if (request.sceneText || sceneName.empty())
        {
            sceneName = sceneName.empty() ? kUnsavedScene : sceneName;
            drafts[m_resources.Find(sceneName)] =
                request.sceneText ? *request.sceneText : SourceText::Read(request.scenePath);
        }
        const auto binary = fs::canonical(request.executable);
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
        if (!m_directory.empty())
        {
            std::error_code ignored;
            fs::remove_all(m_directory, ignored); // Every Play makes one, so only the last stays.
        }
        m_directory = directory;
        auto config = YAML::Clone(m_config);
        config["game"]["scenePath"] = sceneName;
        config["game"]["logPath"] = "editor-play.log"; // The next Play writes over it. output.log has the same lines.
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
        if (!drafts.empty())
        {
            const auto draftsPath = (fs::path(directory) / "drafts.yaml").string();
            SourceText::WriteDrafts(draftsPath, drafts);
            arguments.insert(arguments.end(), {"--drafts", draftsPath});
        }
        if (request.view)
        {
            arguments.insert(arguments.end(),
                             {"--editor-view", std::to_string(kViewMemory), std::to_string(kViewSocket)});
#ifdef __APPLE__
            // macOS slows down apps without a visible window. AppKit reads its settings from the arguments too.
            arguments.insert(arguments.end(), {"-NSAppSleepDisabled", "YES"});
#endif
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
        if (request.view)
        {
            if (result == 0) result = posix_spawn_file_actions_adddup2(&actions, request.view->GetMemory(), kViewMemory);
            if (result == 0) result = posix_spawn_file_actions_adddup2(&actions, request.view->GetOtherEnd(), kViewSocket);
        }
        pid_t pid = -1;
        if (result == 0) result = posix_spawn(&pid, argv[0], &actions, nullptr, argv.data(), env.data());
        posix_spawn_file_actions_destroy(&actions);
        if (result != 0) throw std::runtime_error(std::strerror(result));
        m_pid = pid;
        m_failed = false;
        m_status = "The game is running. Output: " + m_logPath;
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
        m_failed = !WIFEXITED(status) || WEXITSTATUS(status) != 0;
        m_status = WIFEXITED(status) ? "The game ended with code " + std::to_string(WEXITSTATUS(status))
                                     : "The game crashed (signal " + std::to_string(WTERMSIG(status)) + ")";
        m_status += ". Output: " + m_logPath;
    }
    else if (result < 0 && errno == ECHILD)
    {
        m_pid = -1;
        m_status = "The game no longer belongs to the editor.";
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
    m_failed = false; // Ended on purpose
    m_status = "Play stopped. Output: " + m_logPath;
#endif
}
