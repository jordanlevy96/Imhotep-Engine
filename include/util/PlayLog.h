/** @file PlayLog.h Log sink for play runs: what the game's scripts said and what went wrong, by game tick. */
#pragma once

#include "quill/sinks/Sink.h"

#include <atomic>
#include <map>
#include <ostream>
#include <string>

/**
 * @brief Writes one "tick N: level: message" line per script log line and per engine warning or error
 *
 * Lines carry the game tick, not wall-clock time, so two runs of the same game compare equal.
 * Engine info lines are left out, and so are "PERF:" warnings, which depend on machine speed.
 * A message that repeats on consecutive ticks is written once and counted.
 *
 * Quill calls the sink from its own thread. Call Logger::Flush() before BeginTick(), WriteRepeats()
 * or the counters, so everything logged so far has arrived.
 */
class PlayLog : public quill::Sink
{
public:
    explicit PlayLog(std::ostream &out) : m_out(out) {}

    /// Lines from now on belong to this tick; 0, the initial value, is scene loading.
    void BeginTick(int tick) { m_tick = tick; }

    /// Write one line under the current tick, as if it had been logged.
    void Write(quill::LogLevel level, const std::string &message);

    /// List the messages whose repeats were left out, with their counts.
    void WriteRepeats();

    int GetErrorCount() const { return m_errors; }
    int GetWarningCount() const { return m_warnings; }

protected:
    void write_log(quill::MacroMetadata const *metadata, uint64_t timestamp, std::string_view threadId,
                   std::string_view threadName, std::string const &processId, std::string_view loggerName,
                   quill::LogLevel level, std::string_view levelDescription, std::string_view levelShortCode,
                   std::vector<std::pair<std::string, std::string>> const *namedArgs, std::string_view message,
                   std::string_view statement) override;
    void flush_sink() override { m_out.flush(); }

private:
    struct Repeat
    {
        int lastTick = 0;
        int leftOut = 0;
    };

    std::ostream &m_out;
    std::atomic<int> m_tick{0};
    std::atomic<int> m_errors{0};
    std::atomic<int> m_warnings{0};
    std::map<std::string, Repeat> m_seen; ///< By "level: message"
};
