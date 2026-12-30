/**
 * @file Schedule.h
 * @brief Which parts of a grid simulation have something to do, and when
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace imhotep::gridsim
{
    /**
     * @brief The parts that are awake, by number
     *
     * Always visited in number order, whatever order they woke in. That keeps every run the same, also
     * after loading a saved one.
     */
    class AwakeSet
    {
    public:
        void Resize(std::size_t count) { m_words.resize((count + 63) / 64, 0); }
        void Add(std::uint32_t id) { m_words[id / 64] |= std::uint64_t{1} << (id % 64); }
        void Remove(std::uint32_t id) { m_words[id / 64] &= ~(std::uint64_t{1} << (id % 64)); }
        bool Has(std::uint32_t id) const { return (m_words[id / 64] >> (id % 64)) & 1; }

        std::size_t Count() const
        {
            std::size_t count = 0;
            for (std::uint64_t word : m_words)
            {
                for (; word != 0; word &= word - 1)
                {
                    ++count;
                }
            }
            return count;
        }

        /// Calls visit(id) in rising order. The callback may remove its own id, and add any.
        /// One added behind the current id waits for the next pass.
        template <typename Visit>
        void ForEach(Visit visit) const
        {
            for (std::size_t index = 0; index < m_words.size(); ++index)
            {
                std::uint64_t unseen = ~std::uint64_t{0};
                while (const std::uint64_t word = m_words[index] & unseen)
                {
                    const std::uint64_t lowest = word & (~word + 1);
                    unseen = ~(lowest | (lowest - 1));
                    visit(static_cast<std::uint32_t>(index * 64 + BitNumber(lowest)));
                }
            }
        }

    private:
        static unsigned BitNumber(std::uint64_t bit)
        {
            unsigned number = 0;
            for (unsigned half = 32; half != 0; half /= 2)
            {
                if ((bit >> half) != 0)
                {
                    bit >>= half;
                    number += half;
                }
            }
            return number;
        }

        std::vector<std::uint64_t> m_words;
    };

    /// Wakes parts at a set step. Waiting costs nothing, however many wait.
    class AlarmClock
    {
    public:
        void Add(std::uint64_t step, std::uint32_t id) { m_slots[step % Slots].push_back({step, id}); }

        /// Calls wake(id) for each alarm set for @p step. Call once for every step, in order.
        template <typename Wake>
        void Ring(std::uint64_t step, Wake wake)
        {
            auto &slot = m_slots[step % Slots];
            std::size_t kept = 0;
            for (std::size_t i = 0; i < slot.size(); ++i)
            {
                if (slot[i].first == step)
                {
                    wake(slot[i].second);
                }
                else
                {
                    slot[kept++] = slot[i]; // Set for a later round
                }
            }
            slot.resize(kept);
        }

    private:
        static constexpr std::size_t Slots = 1024;
        std::array<std::vector<std::pair<std::uint64_t, std::uint32_t>>, Slots> m_slots;
    };
} // namespace imhotep::gridsim
