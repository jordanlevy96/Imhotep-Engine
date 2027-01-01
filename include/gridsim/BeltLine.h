/**
 * @file BeltLine.h
 * @brief A run of belt that stores the gaps between its items instead of their places
 */

#pragma once

#include "gridsim/Catalog.h"

#include <cstdint>
#include <vector>

namespace imhotep::gridsim
{
    /**
     * @brief The items on one unbroken run of belt, front first
     *
     * An item's distance is how far it still has to go to the end. For each item the line keeps only
     * the free room between it and the item in front (for the first one, the end). When the first item
     * moves, all behind it move along without their numbers changing, so a step costs the same for ten
     * items as for a thousand. When the front is blocked, the items close up one after the other, and
     * the line remembers how many already stand still.
     *
     * A ring has no end: its items go round forever.
     */
    class BeltLine
    {
    public:
        static constexpr std::uint64_t Never = ~std::uint64_t{0};

        /// Whether an item fits at a place, and if not, how far the last item must travel before it might.
        struct Room
        {
            bool fits = false;
            std::size_t index = 0;  ///< Where the item would go in the order, if it fits
            std::uint64_t wait = 0; ///< Units, or Never when no gap will come by
        };

        BeltLine() = default;
        BeltLine(int length, int speed, bool ring) : m_length(length), m_speed(speed), m_ring(ring) {}

        int Length() const { return m_length; }
        int Speed() const { return m_speed; }
        bool IsRing() const { return m_ring; }
        std::size_t Count() const { return m_items.size() - m_head; }
        bool Empty() const { return m_head == m_items.size(); }

        /// Units the last item has moved so far. No item moves further than that in the same time.
        std::uint64_t Travel() const { return m_travel; }

        /// True if a step would move something.
        bool CanMove() const { return m_ring ? !Empty() : m_still < Count(); }

        /// True if the first item is at the end, ready to be handed on.
        bool FrontAtEnd() const { return !m_ring && !Empty() && m_gaps[m_head] == 0; }
        ItemID Front() const { return m_items[m_head]; }
        ItemID ItemAt(std::size_t index) const { return m_items[m_head + index]; } ///< By its place in the order

        /// Moves every item that has room, by up to Speed().
        void Advance();

        /// Takes the first item off. Call only when FrontAtEnd().
        ItemID PopFront();

        /// An item on the line, as FindItem() gives it.
        struct Found
        {
            bool found = false;
            std::size_t index = 0; ///< Its place in the order, front first
            int distance = 0;
        };

        /// The first item from the front that is further than @p past from the end, and for which wanted(item) is true.
        template <typename Wanted>
        Found FindItem(int past, Wanted wanted) const
        {
            int distance = -ItemUnits;
            for (std::size_t i = m_head; i < m_items.size(); ++i)
            {
                distance += ItemUnits + m_gaps[i];
                if (distance > past && wanted(m_items[i]))
                {
                    return {true, i - m_head, distance};
                }
            }
            return {};
        }

        struct Stretch
        {
            int near = 0; ///< Distances to the end
            int far = 0;
        };

        /// Takes off an item that FindItem() found, wherever it is on the line.
        /// @return Where an item has room now
        Stretch Take(const Found &item);

        /// True if there are items on a part of the line and none of them has room to move.
        bool StandsStill(Stretch part) const;

        /// Looks for room for an item whose distance to the end is @p distance. The wait it gives holds
        /// for places at least ItemUnits from the end: nearer, taking the first item off can make room at once.
        /// Take() can make room anywhere.
        Room FindRoom(int distance) const;

        /// Puts an item where FindRoom() found room for it.
        void Insert(const Room &room, int distance, ItemID item);

        /// Calls visit(distance, item) for each item, front first.
        template <typename Visit>
        void ForEachItem(Visit visit) const
        {
            int distance = -ItemUnits;
            for (std::size_t i = m_head; i < m_items.size(); ++i)
            {
                distance += ItemUnits + m_gaps[i];
                visit(distance, m_items[i]);
            }
        }

        /// Adds an item behind all others. For filling a line: the caller keeps the items ItemUnits apart.
        void Append(int distance, ItemID item);

        /// @return What is wrong with the line's numbers, or an empty string
        const char *FindMistake() const;

    private:
        void AdvanceRing();
        void DropTakenItems();

        int m_length = 0;
        int m_speed = 1;
        bool m_ring = false;
        int m_last = 0;             ///< Distance of the last item. Meaningless when empty.
        std::size_t m_head = 0;     ///< Index of the first item; the ones before it were taken off
        std::size_t m_still = 0;    ///< How many items, from the first, have no room to move
        std::uint64_t m_travel = 0; ///< See Travel()
        std::vector<std::int32_t> m_gaps;
        std::vector<ItemID> m_items;
    };
} // namespace imhotep::gridsim
