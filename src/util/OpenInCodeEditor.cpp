/** @file OpenInCodeEditor.cpp Starts a code editor without waiting for it. */

#include "util/OpenInCodeEditor.h"

#include <cstdlib>
#include <filesystem>
#include <vector>

#if defined(__APPLE__) || defined(__linux__)
#include <spawn.h>
#include <sys/wait.h>

#include <cerrno>
#include <thread>

extern char **environ;

namespace
{
    pid_t Start(std::vector<std::string> command)
    {
        std::vector<char *> arguments;
        for (auto &argument : command)
        {
            arguments.push_back(argument.data());
        }
        arguments.push_back(nullptr);
        pid_t pid = -1;
        return posix_spawnp(&pid, arguments[0], nullptr, nullptr, arguments.data(), environ) == 0 ? pid : -1;
    }

    /// For a program that stays open. False if there is no such program.
    bool Launch(const std::vector<std::string> &command)
    {
        const pid_t pid = Start(command);
        if (pid > 0)
        {
            // Someone has to ask how it ended, or it stays in the process list.
            std::thread([pid] { while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {} }).detach();
        }
        return pid > 0;
    }

#ifdef __APPLE__
    /// For macOS's `open`, which ends at once and fails if the app isn't installed.
    bool Run(const std::vector<std::string> &command)
    {
        const pid_t pid = Start(command);
        int status = 0;
        while (pid > 0 && waitpid(pid, &status, 0) < 0)
        {
            if (errno != EINTR)
            {
                return false;
            }
        }
        return pid > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    }
#endif
}
#endif

std::string OpenInCodeEditor(const std::string &path)
{
#if defined(__APPLE__) || defined(__linux__)
    const std::string file = std::filesystem::absolute(path).lexically_normal().string();
    const std::string next = " What you save there shows here.";
    const char *chosen = std::getenv("IMHOTEP_CODE_EDITOR");
    if (chosen && *chosen)
    {
        return Launch({chosen, file}) ? "Opened with " + std::string(chosen) + "." + next
                                      : "IMHOTEP_CODE_EDITOR names '" + std::string(chosen) + "', which can't be started.";
    }
#ifdef __APPLE__
    if (Run({"/usr/bin/open", "-b", "com.microsoft.VSCode", file}))
    {
        return "Opened in Visual Studio Code." + next;
    }
    if (Run({"/usr/bin/open", "-t", file}))
    {
        return "Opened in your text editor." + next;
    }
#else
    if (Launch({"code", file}))
    {
        return "Opened in Visual Studio Code." + next;
    }
    if (Launch({"xdg-open", file}))
    {
        return "Opened with your system's app for it." + next;
    }
#endif
    return "No code editor was found. Set IMHOTEP_CODE_EDITOR to the command that starts yours. The file is " + file;
#else
    return "Opening a code editor works on macOS and Linux so far. The file is " + path;
#endif
}
