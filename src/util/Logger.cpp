#include "util/Logger.h"
#include "quill/Backend.h"
#include "quill/Frontend.h"
#include "quill/sinks/ConsoleSink.h"
#include "quill/sinks/FileSink.h"
#include <algorithm>
#include <cstdlib>
#include <cctype>
#include <vector>

namespace imhotep
{
    namespace
    {
#ifndef IMHOTEP_LOG_LEVEL_STR
#define IMHOTEP_LOG_LEVEL_STR "Info"
#endif

        std::optional<quill::LogLevel> ParseLogLevel(const char *levelStr)
        {
            if (levelStr == nullptr)
            {
                return std::nullopt;
            }

            std::string level(levelStr);
            std::transform(level.begin(), level.end(), level.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

            if (level == "tracel3" || level == "trace3" || level == "trace_l3")
            {
                return quill::LogLevel::TraceL3;
            }
            if (level == "tracel2" || level == "trace2" || level == "trace_l2")
            {
                return quill::LogLevel::TraceL2;
            }
            if (level == "tracel1" || level == "trace1" || level == "trace_l1")
            {
                return quill::LogLevel::TraceL1;
            }
            if (level == "debug")
            {
                return quill::LogLevel::Debug;
            }
            if (level == "info")
            {
                return quill::LogLevel::Info;
            }
            if (level == "warning" || level == "warn")
            {
                return quill::LogLevel::Warning;
            }
            if (level == "error")
            {
                return quill::LogLevel::Error;
            }
            if (level == "critical")
            {
                return quill::LogLevel::Critical;
            }
            if (level == "off" || level == "none")
            {
                return quill::LogLevel::None;
            }

            return std::nullopt;
        }
    } // namespace

    Logger &Logger::GetInstance()
    {
        static Logger instance;
        return instance;
    }

    bool Logger::Initialize(const std::string &log_file)
    {
        if (m_initialized)
        {
            // Already initialized, just return true
            // This allows multiple initialization calls without error
            return true;
        }

        // Start the backend thread
        quill::BackendOptions backend_options;
        quill::Backend::start(backend_options);

        // Create console sink, unless a caller asked for another one in its place
        std::shared_ptr<quill::Sink> console_sink = m_consoleReplacement;
        if (!console_sink)
        {
            console_sink = quill::Frontend::create_or_get_sink<quill::ConsoleSink>("console");
        }

        // Create file sink
        auto file_sink = quill::Frontend::create_or_get_sink<quill::FileSink>(
            log_file,
            []()
            {
                quill::FileSinkConfig config;
                config.set_open_mode('w'); // Overwrite on each run
                config.set_filename_append_option(quill::FilenameAppendOption::None);
                return config;
            }(),
            quill::FileEventNotifier{});

        // Create logger with both console and file output
        std::vector<std::shared_ptr<quill::Sink>> sinks = {std::move(console_sink), std::move(file_sink)};
        if (m_extraSink)
        {
            sinks.push_back(m_extraSink);
        }
        m_logger = quill::Frontend::create_or_get_logger("root", std::move(sinks));

        // Level precedence: SetLogLevel() (e.g. --log-level) > IMHOTEP_LOG_LEVEL env var > build default
        const char *envLevel = std::getenv("IMHOTEP_LOG_LEVEL");
        const std::optional<quill::LogLevel> parsedEnvLevel = ParseLogLevel(envLevel);
        quill::LogLevel level = ParseLogLevel(IMHOTEP_LOG_LEVEL_STR).value_or(quill::LogLevel::Info);
        if (m_level)
        {
            level = *m_level;
        }
        else if (parsedEnvLevel)
        {
            level = *parsedEnvLevel;
        }
        m_logger->set_log_level(level);

        if (envLevel != nullptr && !parsedEnvLevel)
        {
            QUILL_LOG_WARNING(m_logger, "Ignoring unknown IMHOTEP_LOG_LEVEL value '{}'", envLevel);
        }

        // During normal termination, Quill stops its backend via an internal atexit handler.
        // That can run before C++ static destructors, meaning destructors that log can hang while
        // trying to enqueue into a stopped backend. To prevent this, disable logging *before* Quill
        // stops by registering a later atexit handler (runs earlier in reverse-order execution).
        std::atexit([]()
                    {
                        quill::Logger *logger = imhotep::Logger::GetInstance().GetLogger();
                        if (logger)
                        {
                            logger->set_log_level(quill::LogLevel::None);
                        }
                    });

        m_initialized = true;
        return true;
    }

    quill::Logger *Logger::GetLogger()
    {
        return m_logger;
    }

    bool Logger::SetLogLevel(const std::string &level)
    {
        const std::optional<quill::LogLevel> parsed = ParseLogLevel(level.c_str());
        if (!parsed)
        {
            return false;
        }

        m_level = parsed;
        if (m_initialized && m_logger)
        {
            m_logger->set_log_level(*parsed);
        }
        return true;
    }

    bool Logger::IsValidLogLevel(const std::string &level)
    {
        return ParseLogLevel(level.c_str()).has_value();
    }

    void Logger::Flush()
    {
        if (m_initialized && m_logger && quill::Backend::is_running())
        {
            m_logger->flush_log();
        }
    }

    void Logger::Shutdown()
    {
        if (!m_initialized)
            return;
        if (m_logger)
        {
            m_logger->set_log_level(quill::LogLevel::None);
        }
        quill::Backend::stop();
        m_initialized = false;
    }

} // namespace imhotep
