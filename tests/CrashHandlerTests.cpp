/**
 * @file CrashHandlerTests.cpp
 * @brief Crash handler and runtime log level checks (POSIX only)
 *
 * Each case runs in a forked child that initializes the logger, logs a marker, and then
 * crashes (or exits). The parent checks how the child died and what reached the log file.
 */

#include "support/TestFiles.h"
#include "util/CrashHandler.h"
#include "util/Logger.h"

#include <doctest/doctest.h>

#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <stdexcept>
#include <string>

#include <sys/wait.h>
#include <unistd.h>

namespace
{
    /// An exception that escapes body reaches std::terminate, as it would in a real program,
    /// instead of unwinding into the doctest runner that the child inherited.
    void RunOrTerminate(const std::function<void()> &body) noexcept
    {
        body();
    }

    /// Run body in a child process; returns the raw waitpid status.
    int RunInChild(const std::function<void()> &body)
    {
        const pid_t pid = fork();
        if (pid == 0)
        {
            RunOrTerminate(body);
            _exit(0);
        }
        int status = 0;
        waitpid(pid, &status, 0);
        return status;
    }

    /// "signal 11" or "exit code 0", so a failed check says how the child ended.
    std::string HowItEnded(int status)
    {
        return WIFSIGNALED(status) ? "signal " + std::to_string(WTERMSIG(status))
                                   : "exit code " + std::to_string(WEXITSTATUS(status));
    }

    std::string Signal(int number)
    {
        return "signal " + std::to_string(number);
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

// Segfault: stack trace and the last log lines must reach the log file.
TEST_CASE("A segfault logs a stack trace and flushes the log")
{
    const std::string logPath = "logs/crash-handler-segv.log";
    const int status = RunInChild([&]()
    {
        StartLogger(logPath);
        LOG_INFO("marker-before-segv");
        CrashWithNullWrite();
    });
    const std::string log = ReadFile(logPath);
    CHECK_MESSAGE(HowItEnded(status) == Signal(SIGSEGV), "segv child should die from SIGSEGV");
    CHECK_MESSAGE(log == doctest::Contains("marker-before-segv"), "log line before segv was lost");
    CHECK_MESSAGE(log == doctest::Contains("CRASH: SIGSEGV"), "segv crash reason missing from log");
    CHECK_MESSAGE(log == doctest::Contains("Stack trace"), "segv stack trace missing from log");
    CHECK_MESSAGE(log == doctest::Contains("CrashWithNullWrite"), "segv stack trace should name the crashing function");
}

#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
// Jump into unmapped code: the unwinder cannot walk this stack, so the handler must
// still report the caller and flush the log instead of dying silently.
TEST_CASE("A call into unmapped code still reports its caller")
{
    const std::string logPath = "logs/crash-handler-unmapped.log";
    const int status = RunInChild([&]()
    {
        StartLogger(logPath);
        LOG_INFO("marker-before-unmapped-call");
        CrashViaUnmappedCall();
    });
    const std::string log = ReadFile(logPath);
    CHECK_MESSAGE(HowItEnded(status) == Signal(SIGSEGV), "unmapped-call child should die from SIGSEGV");
    CHECK_MESSAGE(log == doctest::Contains("marker-before-unmapped-call"), "log line before unmapped call was lost");
    CHECK_MESSAGE(log == doctest::Contains("CrashViaUnmappedCall"), "unmapped-call trace should name the caller");
}
#endif

// Stack overflow: the handler runs on the alternate stack and must still flush the log.
TEST_CASE("A stack overflow still flushes the log")
{
    const std::string logPath = "logs/crash-handler-overflow.log";
    const int status = RunInChild([&]()
    {
        StartLogger(logPath);
        LOG_INFO("marker-before-overflow");
        OverflowStack(0);
    });
    const std::string log = ReadFile(logPath);
    CHECK_MESSAGE(HowItEnded(status) == Signal(SIGSEGV), "overflow child should die from SIGSEGV");
    CHECK_MESSAGE(log == doctest::Contains("marker-before-overflow"), "log line before overflow was lost");
    CHECK_MESSAGE(log == doctest::Contains("CRASH: SIGSEGV"), "overflow crash reason missing from log");
}

// Uncaught exception: message and stack trace logged, process aborts.
TEST_CASE("An uncaught exception is logged before the abort")
{
    const std::string logPath = "logs/crash-handler-exception.log";
    const int status = RunInChild([&]()
    {
        StartLogger(logPath);
        LOG_INFO("marker-before-throw");
        throw std::runtime_error("boom");
    });
    const std::string log = ReadFile(logPath);
    CHECK_MESSAGE(HowItEnded(status) == Signal(SIGABRT), "throwing child should die from SIGABRT");
    CHECK_MESSAGE(log == doctest::Contains("marker-before-throw"), "log line before throw was lost");
    CHECK_MESSAGE(log == doctest::Contains("uncaught exception: boom"), "exception message missing from log");
    CHECK_MESSAGE(log == doctest::Contains("CRASH: SIGABRT"), "abort stack trace missing from log");
}

// Log level: SetLogLevel() before Initialize() beats the environment variable.
TEST_CASE("SetLogLevel() beats IMHOTEP_LOG_LEVEL")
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
    CHECK_MESSAGE(HowItEnded(status) == "exit code 0", "level-flag child should exit cleanly");
    CHECK_MESSAGE(ReadFile(logPath) == doctest::Contains("marker-debug-visible"),
                  "SetLogLevel(\"DEBUG\") should enable debug output");
}

// Log level: the environment variable applies when no level was set explicitly.
TEST_CASE("IMHOTEP_LOG_LEVEL applies when no level was set")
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
    CHECK_MESSAGE(HowItEnded(status) == "exit code 0", "level-env child should exit cleanly");
    CHECK_MESSAGE(log != doctest::Contains("marker-info-hidden"), "IMHOTEP_LOG_LEVEL=warning should hide info");
    CHECK_MESSAGE(log == doctest::Contains("marker-warning-visible"), "IMHOTEP_LOG_LEVEL=warning should keep warnings");
}
