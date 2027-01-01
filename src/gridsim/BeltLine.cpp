/** @file BeltLine.cpp Items on a run of belt, stored as gaps. */
#include "gridsim/BeltLine.h"

#include <algorithm>
#include <limits>

namespace imhotep::gridsim
{
    void BeltLine::Advance()
    {
        if (m_ring)
        {
            AdvanceRing();
            return;
        }
        // The first item with room pulls all behind it along. If it has less room than a full step,
        // the rest of the step closes the next gap, and so on.
        int left = m_speed;
        for (std::size_t i = m_head + m_still; left > 0 && i < m_gaps.size(); ++i)
        {
            const int used = std::min(left, m_gaps[i]);
            m_gaps[i] -= used;
            left -= used;
            if (m_gaps[i] == 0 && i == m_head + m_still)
            {
                ++m_still;
            }
        }
        m_last -= m_speed - left;
        m_travel += m_speed - left;
    }

    void BeltLine::AdvanceRing()
    {
        if (Empty())
        {
            return;
        }
        m_travel += m_speed;
        const int front = m_gaps[m_head] - m_speed;
        if (front >= 0)
        {
            m_gaps[m_head] = front;
            m_last -= m_speed;
            return;
        }
        // The first item passes the seam and becomes the last. A step is never longer than an item, so
        // no other one passes with it.
        const ItemID item = m_items[m_head];
        const int distance = front + m_length;
        ++m_head;
        if (Empty())
        {
            m_gaps.push_back(distance);
        }
        else
        {
            m_gaps[m_head] += front + ItemUnits;
            m_gaps.push_back(distance - (m_last - m_speed) - ItemUnits);
        }
        m_items.push_back(item);
        m_last = distance;
        DropTakenItems();
    }

    ItemID BeltLine::PopFront()
    {
        const ItemID item = m_items[m_head];
        const int freed = m_gaps[m_head] + ItemUnits;
        ++m_head;
        m_still = 0;
        if (!Empty())
        {
            m_gaps[m_head] += freed;
        }
        DropTakenItems();
        return item;
    }

    bool BeltLine::StandsStill(Stretch part) const
    {
        if (m_ring)
        {
            return false;
        }
        // The items without room touch, from the end on: at 0, ItemUnits, 2 * ItemUnits and so on.
        std::size_t moving = m_head + m_still;
        while (moving < m_gaps.size() && m_gaps[moving] == 0)
        {
            ++moving; // Stopped, but Advance() hasn't come by yet to count it
        }
        const int room = static_cast<int>(moving - m_head) * ItemUnits; // Where the next one will stop
        const int first = (std::max(part.near, 0) + ItemUnits - 1) / ItemUnits * ItemUnits;
        const bool hasStopped = first < room && first <= part.far;
        return hasStopped && (moving == m_gaps.size() || room + m_gaps[moving] > part.far);
    }

    BeltLine::Stretch BeltLine::Take(const Found &taken)
    {
        const std::size_t index = taken.index;
        const bool isLast = index + 1 == Count();
        Stretch room{taken.distance - m_gaps[m_head + index],
                     isLast ? m_length : taken.distance + m_gaps[m_head + index + 1]};
        if (m_ring && index == 0)
        {
            room.near = m_last - m_length + ItemUnits; // Behind the last one, over the seam
        }
        if (m_ring && isLast)
        {
            room.far = m_gaps[m_head] + m_length - ItemUnits;
        }
        if (index == 0)
        {
            PopFront();
            return room;
        }
        const auto place = static_cast<std::ptrdiff_t>(m_head + index);
        const int freed = m_gaps[m_head + index] + ItemUnits;
        if (isLast)
        {
            m_last -= freed;
        }
        else
        {
            m_gaps[m_head + index + 1] += freed;
        }
        m_gaps.erase(m_gaps.begin() + place);
        m_items.erase(m_items.begin() + place);
        m_still = std::min(m_still, index);
        return room;
    }

    void BeltLine::DropTakenItems()
    {
        if (Empty())
        {
            m_gaps.clear();
            m_items.clear();
            m_head = 0;
        }
        else if (m_head >= 32 && m_head * 2 >= m_items.size())
        {
            m_gaps.erase(m_gaps.begin(), m_gaps.begin() + static_cast<std::ptrdiff_t>(m_head));
            m_items.erase(m_items.begin(), m_items.begin() + static_cast<std::ptrdiff_t>(m_head));
            m_head = 0;
        }
    }

    BeltLine::Room BeltLine::FindRoom(int distance) const
    {
        const std::size_t count = Count();
        if (count == 0 || (!m_ring && distance >= m_last + ItemUnits))
        {
            return {true, count, 0};
        }
        // Looks at each gap from the front back, with an item (or an end of the line) on either side.
        // In a ring the gaps go on over the seam: the last item is in front of the first, and the first
        // comes round again behind the last.
        const std::int32_t *gaps = m_gaps.data() + m_head;
        const std::size_t sides = m_ring ? 2 * count : count + 1;
        int inFront = m_ring ? m_last - m_length : -ItemUnits;
        for (std::size_t i = 0; i < sides; ++i)
        {
            int behind = std::numeric_limits<int>::max() / 2;
            if (i == count && m_ring)
            {
                behind = gaps[0] + m_length;
            }
            else if (i != count)
            {
                behind = (i == 0 ? 0 : inFront + ItemUnits) + gaps[i % count];
            }
            if (behind > distance - ItemUnits && behind - inFront >= 2 * ItemUnits)
            {
                const int opens = inFront + ItemUnits; // The first place in this gap with room
                if (opens > distance)
                {
                    return {false, 0, static_cast<std::uint64_t>(opens - distance)};
                }
                if (behind >= distance + ItemUnits)
                {
                    return {true, std::min(i, count), 0};
                }
            }
            inFront = behind;
        }
        return {false, 0, Never};
    }

    void BeltLine::Insert(const Room &room, int distance, ItemID item)
    {
        const std::size_t count = Count();
        if (room.index == count)
        {
            Append(distance, item);
            return;
        }
        const std::size_t place = m_head + room.index;
        // Distance of the item in front, or one item's length past the end when there is none.
        int inFront = -ItemUnits;
        for (std::size_t i = m_head; i < place; ++i)
        {
            inFront += ItemUnits + m_gaps[i];
        }
        const int before = distance - inFront - ItemUnits;
        m_gaps[place] -= before + ItemUnits;
        m_gaps.insert(m_gaps.begin() + static_cast<std::ptrdiff_t>(place), before);
        m_items.insert(m_items.begin() + static_cast<std::ptrdiff_t>(place), item);
        m_still = std::min(m_still, room.index);
    }

    void BeltLine::Append(int distance, ItemID item)
    {
        m_gaps.push_back(Empty() ? distance : distance - m_last - ItemUnits);
        m_items.push_back(item);
        m_last = distance;
    }

    const char *BeltLine::FindMistake() const
    {
        if (m_gaps.size() != m_items.size() || m_head > m_items.size() || m_still > Count())
        {
            return "a line's lists don't match";
        }
        int at = -ItemUnits;
        for (std::size_t i = m_head; i < m_gaps.size(); ++i)
        {
            if (m_gaps[i] < 0)
            {
                return "two items overlap";
            }
            if (m_gaps[i] != 0 && i < m_head + m_still)
            {
                return "an item counted as still has room to move";
            }
            at += ItemUnits + m_gaps[i];
        }
        if (Empty())
        {
            return "";
        }
        if (at != m_last)
        {
            return "the last item isn't where the line thinks";
        }
        if (at > m_length || (m_ring && m_gaps[m_head] + m_length - at < ItemUnits))
        {
            return "a line holds more items than fit";
        }
        return "";
    }
} // namespace imhotep::gridsim
