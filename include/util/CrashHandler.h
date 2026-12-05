/**
 * @file CrashHandler.h
 * @brief Prints a stack trace and flushes pending log lines when the process crashes
 */

#pragma once

namespace imhotep
{

    /**
     * @brief Process-wide crash reporting
     *
     * On a fatal signal (SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT) on macOS/Linux, or an
     * unhandled SEH exception on Windows, the handler:
     *   1. writes the signal and a raw stack trace to stderr,
     *   2. logs the (demangled) stack trace through the Logger and flushes it to disk,
     *   3. restores the default handler and re-raises, so exit status and core dumps
     *      behave as if no handler were installed.
     *
     * Uncaught C++ exceptions are logged via std::set_terminate before aborting.
     *
     * @note Install as early as possible in main(). Logging steps are skipped if the
     *       Logger has not been initialized or the crash is on the logging backend thread.
     */
    class CrashHandler
    {
    public:
        /**
         * @brief Install the crash handlers (safe to call more than once)
         */
        static void Install();
    };

} // namespace imhotep
