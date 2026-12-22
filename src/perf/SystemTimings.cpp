/**
 * @file SystemTimings.cpp
 * @brief Per-system timing samples and summaries
 */

#include "perf/SystemTimings.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace imhotep::perf
{
    void SystemTimings::Record(const std::string &system, double ms)
    {
        auto it = m_samples.find(system);
        if (it == m_samples.end())
        {
            m_order.push_back(system);
            it = m_samples.emplace(system, std::vector<double>()).first;
        }
        it->second.push_back(ms);
    }

    void SystemTimings::Clear()
    {
        m_order.clear();
        m_samples.clear();
    }

    std::vector<SystemTimingSummary> SystemTimings::Summarize() const
    {
        std::vector<SystemTimingSummary> summaries;
        summaries.reserve(m_order.size());
        for (const std::string &name : m_order)
        {
            summaries.push_back(SummarizeSamples(name, m_samples.at(name)));
        }
        return summaries;
    }

    SystemTimingSummary SystemTimings::SummarizeSamples(const std::string &name, std::vector<double> samplesMs)
    {
        SystemTimingSummary summary;
        summary.name = name;
        summary.samples = samplesMs.size();
        if (samplesMs.empty())
        {
            return summary;
        }

        std::sort(samplesMs.begin(), samplesMs.end());
        // Nearest-rank percentile: the smallest sample with at least p% of samples at or below it.
        const auto percentile = [&samplesMs](double p)
        {
            const size_t rank = static_cast<size_t>(std::ceil(p / 100.0 * samplesMs.size()));
            return samplesMs[std::max<size_t>(rank, 1) - 1];
        };

        summary.totalMs = std::accumulate(samplesMs.begin(), samplesMs.end(), 0.0);
        summary.meanMs = summary.totalMs / samplesMs.size();
        summary.p50Ms = percentile(50.0);
        summary.p95Ms = percentile(95.0);
        summary.maxMs = samplesMs.back();
        return summary;
    }
}
