#include "util/CrashHandler.h"
#include "util/Logger.h"

#include "quill/Backend.h"
#include "quill/backend/ThreadUtilities.h"

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#else
#include <cxxabi.h>
#include <dlfcn.h>
#include <pthread.h>
#include <setjmp.h>
#include <unistd.h>
#if defined(__linux__)
#include <ucontext.h> // macOS rejects this header without _XOPEN_SOURCE; only Linux reads it
#endif
#if __has_include(<execinfo.h>)
#include <execinfo.h>
#define IMHOTEP_HAS_EXECINFO 1
#endif
#endif

namespace imhotep
{
    namespace
    {
        constexpr int kMaxFrames = 64;

        std::atomic<bool> g_installed{false};
        std::atomic<bool> g_handlingCrash{false};

        /// True when it is safe to log and flush from the current thread.
        bool CanLogFromThisThread()
        {
            if (Logger::GetInstance().GetLogger() == nullptr || !quill::Backend::is_running())
            {
                return false;
            }
            // The backend thread drains the log queue, so flushing from it would deadlock.
            return quill::detail::get_thread_id() != quill::Backend::get_thread_id();
        }

        void WriteStderr(const char *text)
        {
#if defined(_WIN32)
            std::fputs(text, stderr);
            std::fflush(stderr);
#else
            // write() is async-signal-safe; stdio is not.
            ssize_t ignored = write(STDERR_FILENO, text, std::strlen(text));
            (void)ignored;
#endif
        }

        /// Human-readable description of one stack frame. Not async-signal-safe (allocates).
        std::string DescribeFrame(void *address)
        {
            char buffer[64];
            std::snprintf(buffer, sizeof(buffer), "%p", address);
            std::string description = buffer;

#if defined(_WIN32)
            HANDLE process = GetCurrentProcess();
            alignas(SYMBOL_INFO) char symbolStorage[sizeof(SYMBOL_INFO) + MAX_SYM_NAME];
            SYMBOL_INFO *symbol = reinterpret_cast<SYMBOL_INFO *>(symbolStorage);
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol->MaxNameLen = MAX_SYM_NAME;
            DWORD64 displacement = 0;
            if (SymFromAddr(process, reinterpret_cast<DWORD64>(address), &displacement, symbol))
            {
                description += " ";
                description += symbol->Name;
                IMAGEHLP_LINE64 line{};
                line.SizeOfStruct = sizeof(line);
                DWORD lineDisplacement = 0;
                if (SymGetLineFromAddr64(process, reinterpret_cast<DWORD64>(address), &lineDisplacement, &line))
                {
                    description += " (";
                    description += line.FileName;
                    description += ":" + std::to_string(line.LineNumber) + ")";
                }
            }
#else
            Dl_info info{};
            if (dladdr(address, &info) != 0 && info.dli_fname != nullptr)
            {
                const char *module = std::strrchr(info.dli_fname, '/');
                module = module ? module + 1 : info.dli_fname;

                // Module-relative offset: resolve with `addr2line -C -f -e <module> <offset>`
                // (Linux) or `atos -o <module> -l <base> <address>` (macOS).
                std::snprintf(buffer, sizeof(buffer), "+0x%zx",
                              static_cast<size_t>(static_cast<char *>(address) - static_cast<char *>(info.dli_fbase)));
                description += " ";
                description += module;
                description += buffer;

                if (info.dli_sname != nullptr)
                {
                    int status = 0;
                    char *demangled = abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status);
                    description += " ";
                    description += (status == 0 && demangled != nullptr) ? demangled : info.dli_sname;
                    std::free(demangled);
                }
            }
#endif
            return description;
        }

        /// Log the crash reason and stack trace, then flush so nothing pending is lost.
        void LogCrash(const char *reason, const char *traceNote, void *const *frames, int frameCount)
        {
            if (!CanLogFromThisThread())
            {
                WriteStderr("(logger not running, or crash on the logging thread: trace not written to the log file)\n");
                return;
            }

            LOG_CRITICAL("CRASH: {}", reason);
            if (traceNote != nullptr)
            {
                LOG_CRITICAL("Full stack trace unavailable: {}. Showing the faulting PC and its caller where known.", traceNote);
            }
            LOG_CRITICAL("Stack trace ({} frames):", frameCount);
            for (int i = 0; i < frameCount; ++i)
            {
                LOG_CRITICAL("  #{:<2} {}", i, DescribeFrame(frames[i]));
            }
            Logger::GetInstance().Flush();
        }

        void TerminateHandler()
        {
            std::string message = "std::terminate called without an active exception";
            if (std::exception_ptr exception = std::current_exception())
            {
                try
                {
                    std::rethrow_exception(exception);
                }
                catch (const std::exception &e)
                {
                    message = std::string("uncaught exception: ") + e.what();
                }
                catch (...)
                {
                    message = "uncaught exception of unknown type";
                }
            }

            WriteStderr("\n*** ");
            WriteStderr(message.c_str());
            WriteStderr(" ***\n");
            if (CanLogFromThisThread())
            {
                LOG_CRITICAL("{}", message);
            }

            // SIGABRT is handled below, which prints the stack trace and flushes the log.
            std::abort();
        }

#if defined(_WIN32)
        void ReportCrash(const char *reason)
        {
            void *frames[kMaxFrames];
            const int frameCount = static_cast<int>(CaptureStackBackTrace(0, kMaxFrames, frames, nullptr));

            WriteStderr("\n*** Imhotep crashed: ");
            WriteStderr(reason);
            WriteStderr(" ***\nStack trace:\n");
            for (int i = 0; i < frameCount; ++i)
            {
                const std::string line = "  #" + std::to_string(i) + " " + DescribeFrame(frames[i]) + "\n";
                WriteStderr(line.c_str());
            }

            LogCrash(reason, nullptr, frames, frameCount);
        }

        LONG WINAPI UnhandledExceptionHandler(EXCEPTION_POINTERS *exceptionInfo)
        {
            if (!g_handlingCrash.exchange(true))
            {
                char reason[64];
                std::snprintf(reason, sizeof(reason), "unhandled exception 0x%08lX",
                              static_cast<unsigned long>(exceptionInfo->ExceptionRecord->ExceptionCode));
                ReportCrash(reason);
            }
            return EXCEPTION_CONTINUE_SEARCH;
        }

        void AbortSignalHandler(int sig)
        {
            if (!g_handlingCrash.exchange(true))
            {
                ReportCrash("SIGABRT (abort)");
            }
            std::signal(sig, SIG_DFL);
            std::raise(sig);
        }
#else
        const char *SignalName(int sig)
        {
            switch (sig)
            {
            case SIGSEGV:
                return "SIGSEGV (segmentation fault)";
            case SIGBUS:
                return "SIGBUS (bus error)";
            case SIGILL:
                return "SIGILL (illegal instruction)";
            case SIGFPE:
                return "SIGFPE (arithmetic exception)";
            case SIGABRT:
                return "SIGABRT (abort)";
            default:
                return "fatal signal";
            }
        }

        // State for recovering from a second fault raised while unwinding the stack.
        pthread_t g_crashThread;
        volatile sig_atomic_t g_unwinding = 0;
        sigjmp_buf g_unwindRecovery;

        /// Faulting PC from the signal context. Returns false on unhandled platforms.
        bool ReadFaultPc(void *context, void *&pc)
        {
#if defined(__linux__) && defined(__x86_64__)
            pc = reinterpret_cast<void *>(static_cast<const ucontext_t *>(context)->uc_mcontext.gregs[REG_RIP]);
            return true;
#elif defined(__linux__) && defined(__aarch64__)
            pc = reinterpret_cast<void *>(static_cast<const ucontext_t *>(context)->uc_mcontext.pc);
            return true;
#elif defined(__APPLE__) && defined(__aarch64__)
            pc = reinterpret_cast<void *>(
                __darwin_arm_thread_state64_get_pc(static_cast<const ucontext_t *>(context)->uc_mcontext->__ss));
            return true;
#elif defined(__APPLE__) && defined(__x86_64__)
            pc = reinterpret_cast<void *>(static_cast<const ucontext_t *>(context)->uc_mcontext->__ss.__rip);
            return true;
#else
            (void)context;
            pc = nullptr;
            return false;
#endif
        }

        /// Most likely return address of the faulting frame. On x86-64 this reads the stack,
        /// which can itself fault (e.g. stack overflow), so call it under the unwind guard.
        void *ReadFaultCaller(void *context)
        {
#if defined(__linux__) && defined(__x86_64__)
            // After a call to a bad address, the return address is on top of the stack.
            const ucontext_t *uc = static_cast<const ucontext_t *>(context);
            return *reinterpret_cast<void *const *>(uc->uc_mcontext.gregs[REG_RSP]);
#elif defined(__linux__) && defined(__aarch64__)
            return reinterpret_cast<void *>(static_cast<const ucontext_t *>(context)->uc_mcontext.regs[30]); // LR
#elif defined(__APPLE__) && defined(__aarch64__)
            return reinterpret_cast<void *>(
                __darwin_arm_thread_state64_get_lr(static_cast<const ucontext_t *>(context)->uc_mcontext->__ss));
#elif defined(__APPLE__) && defined(__x86_64__)
            return *reinterpret_cast<void *const *>(static_cast<const ucontext_t *>(context)->uc_mcontext->__ss.__rsp);
#else
            (void)context;
            return nullptr;
#endif
        }

#if defined(__APPLE__) && defined(IMHOTEP_HAS_EXECINFO)
        /// macOS backtrace() walks frame pointers from the handler, which skips the function
        /// that faulted (leaf functions keep no frame record). Insert its PC after _sigtramp.
        void InsertFaultingPc(void **frames, int &frameCount, void *pc)
        {
            int insertAt = 0;
            for (int i = 0; i < frameCount; ++i)
            {
                if (frames[i] == pc)
                {
                    return; // already present
                }
                Dl_info info{};
                if (insertAt == 0 && dladdr(frames[i], &info) != 0 && info.dli_sname != nullptr &&
                    std::strcmp(info.dli_sname, "_sigtramp") == 0)
                {
                    insertAt = i + 1;
                }
            }
            if (frameCount >= kMaxFrames)
            {
                frameCount = kMaxFrames - 1;
            }
            for (int i = frameCount; i > insertAt; --i)
            {
                frames[i] = frames[i - 1];
            }
            frames[insertAt] = pc;
            ++frameCount;
        }
#endif

        void FatalSignalHandler(int sig, siginfo_t *info, void *context)
        {
            // Handlers run with SA_NODEFER, so a fault inside the handler re-enters here.
            if (g_handlingCrash.exchange(true))
            {
                if (pthread_equal(pthread_self(), g_crashThread))
                {
                    if (g_unwinding)
                    {
                        siglongjmp(g_unwindRecovery, 1); // unwinder faulted; fall back below
                    }
                    // The report itself crashed: give up and let the default action run.
                    signal(sig, SIG_DFL);
                    raise(sig);
                    return;
                }
                // Another thread is reporting a crash and will terminate the process.
                // Wait; the alarm set by that thread ends the process if it hangs.
                for (;;)
                {
                    pause();
                }
            }
            g_crashThread = pthread_self();

            // If symbolizing or flushing hangs (e.g. corrupted heap), SIGALRM kills the process.
            alarm(10);

            char reason[96];
            if ((sig == SIGSEGV || sig == SIGBUS) && info != nullptr)
            {
                std::snprintf(reason, sizeof(reason), "%s at address %p", SignalName(sig), info->si_addr);
            }
            else
            {
                std::snprintf(reason, sizeof(reason), "%s", SignalName(sig));
            }

            WriteStderr("\n*** Imhotep crashed: ");
            WriteStderr(reason);
            WriteStderr(" ***\n");

            void *frames[kMaxFrames];
            int frameCount = 0;
            const char *traceNote = nullptr;

            // A jump into unmapped code (e.g. a function pointer into an unloaded library) makes
            // the unwinder fault, so in that case report the PC and its caller instead.
            void *pc = nullptr;
            void *caller = nullptr;
            Dl_info pcInfo{};
            const bool havePc = ReadFaultPc(context, pc);
            const bool pcUnmapped = havePc && dladdr(pc, &pcInfo) == 0;

            // Anything below may fault again (bad stack pointer, unwinder reading unmapped
            // code); the reentrant handler then jumps back here and we report what we have.
            g_unwinding = 1;
            if (sigsetjmp(g_unwindRecovery, 1) == 0)
            {
                if (pcUnmapped)
                {
                    caller = ReadFaultCaller(context);
                }
#ifdef IMHOTEP_HAS_EXECINFO
                else
                {
                    frameCount = backtrace(frames, kMaxFrames);
#if defined(__APPLE__)
                    if (havePc)
                    {
                        InsertFaultingPc(frames, frameCount, pc);
                    }
#endif
                }
#endif
            }
            else
            {
                frameCount = 0;
                caller = nullptr;
                traceNote = "stack unwinding faulted";
            }
            g_unwinding = 0;

            if (frameCount == 0 && havePc)
            {
                frames[frameCount++] = pc;
                if (caller != nullptr)
                {
                    frames[frameCount++] = caller;
                }
                if (traceNote == nullptr)
                {
                    traceNote = "crashed outside any loaded module (call into unloaded code?)";
                }
            }

            if (traceNote != nullptr)
            {
                WriteStderr("Full stack trace unavailable: ");
                WriteStderr(traceNote);
                WriteStderr(". Showing the faulting PC and its caller where known.\n");
            }
            WriteStderr("Stack trace:\n");
#ifdef IMHOTEP_HAS_EXECINFO
            backtrace_symbols_fd(frames, frameCount, STDERR_FILENO);
#endif
            LogCrash(reason, traceNote, frames, frameCount);

            // Re-raise with the default action so the exit status and core dumps are unchanged.
            struct sigaction defaultAction{};
            defaultAction.sa_handler = SIG_DFL;
            sigemptyset(&defaultAction.sa_mask);
            sigaction(sig, &defaultAction, nullptr);
            raise(sig);
        }

        void InstallAlternateStack()
        {
            // Lets the handler run after a stack overflow on the installing (main) thread.
            constexpr size_t kAltStackSize = 256 * 1024;
            static void *altStack = std::malloc(kAltStackSize);
            if (altStack == nullptr)
            {
                return;
            }
            stack_t stack{};
            stack.ss_sp = altStack;
            stack.ss_size = kAltStackSize;
            stack.ss_flags = 0;
            sigaltstack(&stack, nullptr);
        }
#endif
    } // namespace

    void CrashHandler::Install()
    {
        if (g_installed.exchange(true))
        {
            return;
        }

        std::set_terminate(TerminateHandler);

#if defined(_WIN32)
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
        SymInitialize(GetCurrentProcess(), nullptr, TRUE);
        SetUnhandledExceptionFilter(UnhandledExceptionHandler);
        std::signal(SIGABRT, AbortSignalHandler);
#else
#ifdef IMHOTEP_HAS_EXECINFO
        // The first backtrace() call may load libgcc and allocate; do it now, not mid-crash.
        void *warmup[1];
        backtrace(warmup, 1);
#endif
        InstallAlternateStack();

        struct sigaction action{};
        action.sa_sigaction = FatalSignalHandler;
        action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
        sigemptyset(&action.sa_mask);
        for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT})
        {
            sigaction(sig, &action, nullptr);
        }
#endif
    }

} // namespace imhotep
