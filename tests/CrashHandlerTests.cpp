/**
 * @file CrashHandlerTests.cpp
 * @brief Crash handler and runtime log level checks (POSIX only)
 *
 * Each case runs in a forked child that initializes the logger, logs a marker, and then
 * crashes (or exits). The parent checks how the child died and what reached the log file.
 */

#include "util/CrashHandler.h"
#include "util/Logger.h"

#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

#include <sys/wait.h>
#include <unistd.h>

namespace
{
    int g_failures = 0;

    void Expect(bool condition, const std::string &message)
    {
        if (!condition)
        {
            std::cerr << "FAIL: " << message << "\n";
            ++g_failures;
        }
    }

    std::string ReadFile(const std::string &path)
    {
        std::ifstream file(path);
        std::stringstream contents;
        contents << file.rdbuf();
        return contents.str();
    }

    /// Run body in a child process; returns the raw waitpid status.
    int RunInChild(const std::function<void()> &body)
    {
        const pid_t pid = fork();
        if (pid == 0)
        {
            body();
            _exit(0);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        return status;
    }

    void StartLogger(const std::string &logPath)
    {
        imhotep::CrashHandler::Install();
        imhotep::Logger::GetInstance().Initialize(logPath);
    }

} // namespace

// External linkage (outside the anonymous namespace) so the stack trace can name it.
__attribute__((noinline)) void CrashWithNullWrite()
{
    int *volatile pointer = nullptr; // volatile keeps the compiler from folding the null store away
    *static_cast<volatile int *>(pointer) = 42;
}

volatile int g_afterCall = 0;

// Calls through a pointer to unmapped memory, as when a library has been unloaded.
__attribute__((noinline)) void CrashViaUnmappedCall()
{
    using Function = void (*)();
    Function volatile function = reinterpret_cast<Function>(static_cast<std::uintptr_t>(0x10));
    function();
    g_afterCall = 1; // prevents a tail call, so the return address stays in this function
}

// Unbounded recursion on the main thread overflows the stack into its guard page.
__attribute__((noinline)) int OverflowStack(int depth)
{
    volatile char padding[4096];
    padding[0] = static_cast<char>(depth);
    return OverflowStack(depth + 1) + padding[0];
}

int main()
{
    // Segfault: stack trace and the last log lines must reach the log file.
    {
        const std::string logPath = "logs/crash-handler-segv.log";
        const int status = RunInChild([&]()
                                      {
                                          StartLogger(logPath);
                                          LOG_INFO("marker-before-segv");
                                          CrashWithNullWrite();
                                      });
        const std::string log = ReadFile(logPath);
        Expect(WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV, "segv child should die from SIGSEGV (status " + std::to_string(status) + ")");
        Expect(log.find("marker-before-segv") != std::string::npos, "log line before segv was lost");
        Expect(log.find("CRASH: SIGSEGV") != std::string::npos, "segv crash reason missing from log");
        Expect(log.find("Stack trace") != std::string::npos, "segv stack trace missing from log");
        Expect(log.find("CrashWithNullWrite") != std::string::npos, "segv stack trace should name the crashing function");
    }

#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
    // Jump into unmapped code: the unwinder cannot walk this stack, so the handler must
    // still report the caller and flush the log instead of dying silently.
    {
        const std::string logPath = "logs/crash-handler-unmapped.log";
        const int status = RunInChild([&]()
                                      {
                                          StartLogger(logPath);
                                          LOG_INFO("marker-before-unmapped-call");
                                          CrashViaUnmappedCall();
                                      });
        const std::string log = ReadFile(logPath);
        Expect(WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV, "unmapped-call child should die from SIGSEGV");
        Expect(log.find("marker-before-unmapped-call") != std::string::npos, "log line before unmapped call was lost");
        Expect(log.find("CrashViaUnmappedCall") != std::string::npos, "unmapped-call trace should name the caller");
    }
#endif

    // Stack overflow: the handler runs on the alternate stack and must still flush the log.
    {
        const std::string logPath = "logs/crash-handler-overflow.log";
        const int status = RunInChild([&]()
                                      {
                                          StartLogger(logPath);
                                          LOG_INFO("marker-before-overflow");
                                          OverflowStack(0);
                                      });
        const std::string log = ReadFile(logPath);
        Expect(WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV, "overflow child should die from SIGSEGV");
        Expect(log.find("marker-before-overflow") != std::string::npos, "log line before overflow was lost");
        Expect(log.find("CRASH: SIGSEGV") != std::string::npos, "overflow crash reason missing from log");
    }

    // Uncaught exception: message and stack trace logged, process aborts.
    {
        const std::string logPath = "logs/crash-handler-exception.log";
        const int status = RunInChild([&]()
                                      {
                                          StartLogger(logPath);
                                          LOG_INFO("marker-before-throw");
                                          throw std::runtime_error("boom");
                                      });
        const std::string log = ReadFile(logPath);
        Expect(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT, "throwing child should die from SIGABRT");
        Expect(log.find("marker-before-throw") != std::string::npos, "log line before throw was lost");
        Expect(log.find("uncaught exception: boom") != std::string::npos, "exception message missing from log");
        Expect(log.find("CRASH: SIGABRT") != std::string::npos, "abort stack trace missing from log");
    }

    // Log level: SetLogLevel() before Initialize() beats the environment variable.
    {
        const std::string logPath = "logs/crash-handler-level-flag.log";
        const int status = RunInChild([&]()
                                      {
                                          setenv("IMHOTEP_LOG_LEVEL", "error", 1);
                                          imhotep::Logger &logger = imhotep::Logger::GetInstance();
                                          if (logger.SetLogLevel("not-a-level") || !logger.SetLogLevel("DEBUG"))
                                          {
                                              _exit(3);
                                          }
                                          StartLogger(logPath);
                                          LOG_DEBUG("marker-debug-visible");
                                          logger.Shutdown();
                                      });
        Expect(WIFEXITED(status) && WEXITSTATUS(status) == 0, "level-flag child should exit cleanly");
        Expect(ReadFile(logPath).find("marker-debug-visible") != std::string::npos,
               "SetLogLevel(\"DEBUG\") should enable debug output");
    }

    // Log level: the environment variable applies when no level was set explicitly.
    {
        const std::string logPath = "logs/crash-handler-level-env.log";
        const int status = RunInChild([&]()
                                      {
                                          setenv("IMHOTEP_LOG_LEVEL", "warning", 1);
                                          StartLogger(logPath);
                                          LOG_INFO("marker-info-hidden");
                                          LOG_WARNING("marker-warning-visible");
                                          imhotep::Logger::GetInstance().Shutdown();
                                      });
        const std::string log = ReadFile(logPath);
        Expect(WIFEXITED(status) && WEXITSTATUS(status) == 0, "level-env child should exit cleanly");
        Expect(log.find("marker-info-hidden") == std::string::npos, "IMHOTEP_LOG_LEVEL=warning should hide info");
        Expect(log.find("marker-warning-visible") != std::string::npos, "IMHOTEP_LOG_LEVEL=warning should keep warnings");
    }

    if (g_failures == 0)
    {
        std::cout << "Crash handler tests passed\n";
        return 0;
    }
    return 1;
}
