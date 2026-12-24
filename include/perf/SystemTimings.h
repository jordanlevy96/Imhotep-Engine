/**
 * @file SystemTimings.h
 * @brief Per-system wall-clock timing samples and summaries
 *
 * Collects one sample per system call (for example one ScriptSystem::Update per tick)
 * and summarizes them as milliseconds per tick. Pass a null SystemTimings to
 * ScopedSystemTimer to turn timing off at near-zero cost.
 */

#pragma once

#include <chrono>
#include <ostream>
#include <string>
#include <unordered_map>
#include <vector>

namespace imhotep::perf
{
    /**
     * @brief Summary of one system's samples, in milliseconds
     */
    struct SystemTimingSummary
    {
        std::string name;      ///< System name as recorded
        size_t samples = 0;    ///< Number of recorded calls
        double meanMs = 0.0;   ///< Mean time per call
        double p50Ms = 0.0;    ///< Median time per call
        double p95Ms = 0.0;    ///< 95th percentile time per call (nearest rank)
        double maxMs = 0.0;    ///< Slowest call
        double totalMs = 0.0;  ///< Sum of all calls
    };

    /**
     * @brief Accumulates timing samples keyed by system name
     *
     * Not thread-safe; record from the thread that runs the systems.
     */
    class SystemTimings
    {
    public:
        /**
         * @brief Record one call's duration
         * @param system System name (summaries keep first-recorded order)
         * @param ms Duration in milliseconds
         */
        void Record(const std::string &system, double ms);

        /// Drop all samples (for example after warmup ticks)
        void Clear();

        /**
         * @brief Keep only the newest @p limit samples per system (0, the default, keeps all)
         *
         * Use it for a rolling window in a long-running loop such as the Editor's.
         */
        void SetSampleLimit(size_t limit);

        /// Summaries for every recorded system, in first-recorded order
        std::vector<SystemTimingSummary> Summarize() const;

        /**
         * @brief Summarize an arbitrary list of samples
         * @param name Label for the summary
         * @param samplesMs Samples in milliseconds
         */
        static SystemTimingSummary SummarizeSamples(const std::string &name, std::vector<double> samplesMs);

        /**
         * @brief Write a summary's figures as JSON object members (no surrounding braces)
         * @param unit Key for the per-call figures, for example "ms_per_frame"
         *
         * Writes: "<unit>": {"mean", "p50", "p95", "max"}, "total_ms", "samples".
         */
        static void WriteSummaryJsonFields(std::ostream &out, const SystemTimingSummary &summary, const char *unit);

    private:
        size_t m_sampleLimit = 0;                                     ///< 0 keeps every sample
        std::vector<std::string> m_order;                             ///< First-recorded order
        std::unordered_map<std::string, std::vector<double>> m_samples; ///< Name -> samples (ms)
    };

    /**
     * @brief Times its own lifetime and records it on destruction
     *
     * @code
     * {
     *     ScopedSystemTimer timer(&timings, "TweenSystem");
     *     TweenSystem::Update(delta);
     * }
     * @endcode
     */
    class ScopedSystemTimer
    {
    public:
        /**
         * @param timings Destination; nullptr disables timing
         * @param system System name to record under
         */
        ScopedSystemTimer(SystemTimings *timings, const char *system)
            : m_timings(timings), m_system(system)
        {
            if (m_timings)
            {
                m_start = std::chrono::steady_clock::now();
            }
        }

        ~ScopedSystemTimer()
        {
            if (m_timings)
            {
                const auto elapsed = std::chrono::steady_clock::now() - m_start;
                m_timings->Record(m_system, std::chrono::duration<double, std::milli>(elapsed).count());
            }
        }

        ScopedSystemTimer(const ScopedSystemTimer &) = delete;
        ScopedSystemTimer &operator=(const ScopedSystemTimer &) = delete;

    private:
        SystemTimings *m_timings;
        const char *m_system;
        std::chrono::steady_clock::time_point m_start;
    };
}
