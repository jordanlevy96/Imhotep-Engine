/** @file PlayLog.cpp Filtering, tick labels and repeat counting for play run logs. */
#include "util/PlayLog.h"

namespace
{
    const std::string kLuaTag = "[Lua] ";

    const char *LevelName(quill::LogLevel level)
    {
        if (level >= quill::LogLevel::Error)
        {
            return "error";
        }
        if (level >= quill::LogLevel::Warning)
        {
            return "warning";
        }
        return level >= quill::LogLevel::Info ? "info" : "debug";
    }

    std::string TickLabel(int tick)
    {
        return tick == 0 ? "load" : "tick " + std::to_string(tick);
    }
}

void PlayLog::write_log(quill::MacroMetadata const *, uint64_t, std::string_view, std::string_view,
                        std::string const &, std::string_view, quill::LogLevel level, std::string_view,
                        std::string_view, std::vector<std::pair<std::string, std::string>> const *,
                        std::string_view message, std::string_view)
{
    const bool fromLua = message.compare(0, kLuaTag.size(), kLuaTag) == 0;
    if ((level < quill::LogLevel::Warning && !fromLua) || message.find("PERF:") != std::string_view::npos)
    {
        return;
    }
    Write(level, std::string(fromLua ? message.substr(kLuaTag.size()) : message));
}

void PlayLog::Write(quill::LogLevel level, const std::string &message)
{
    if (level >= quill::LogLevel::Error)
    {
        ++m_errors;
    }
    else if (level >= quill::LogLevel::Warning)
    {
        ++m_warnings;
    }

    const int tick = m_tick;
    const std::string line = std::string(LevelName(level)) + ": " + message;
    const auto [entry, isNew] = m_seen.try_emplace(line);
    Repeat &repeat = entry->second;
    const bool repeats = !isNew && tick <= repeat.lastTick + 1;
    repeat.lastTick = tick;
    if (repeats)
    {
        ++repeat.leftOut;
        return;
    }
    m_out << TickLabel(tick) << ": " << line << '\n';
}

void PlayLog::WriteRepeats()
{
    for (const auto &[line, repeat] : m_seen)
    {
        if (repeat.leftOut > 0)
        {
            // The first line is enough to recognize it; the full text, with any traceback, is above.
            m_out << "repeated " << repeat.leftOut << (repeat.leftOut == 1 ? " more time" : " more times")
                  << ", last in " << TickLabel(repeat.lastTick) << ": " << line.substr(0, line.find('\n')) << '\n';
        }
    }
}
