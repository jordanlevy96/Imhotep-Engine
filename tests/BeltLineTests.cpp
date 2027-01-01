/**
 * @file BeltLineTests.cpp
 * @brief Checks BeltLine against a plain model that moves every item by itself
 */

#include "gridsim/BeltLine.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <random>
#include <string>
#include <vector>

using namespace imhotep::gridsim;

namespace
{
    /// The slow, obvious belt: a distance to the end for each item, front first.
    struct PlainBelt
    {
        int length;
        int speed;
        bool ring;
        std::vector<std::pair<int, ItemID>> items;

        void Advance()
        {
            if (ring)
            {
                for (auto &item : items)
                {
                    item.first -= speed;
                }
                if (!items.empty() && items.front().first < 0)
                {
                    auto passed = items.front();
                    passed.first += length;
                    items.erase(items.begin());
                    items.push_back(passed);
                }
                return;
            }
            int nearest = 0;
            for (auto &item : items)
            {
                item.first = std::max(item.first - speed, std::min(item.first, nearest));
                nearest = item.first + ItemUnits;
            }
        }

        bool Fits(int distance) const
        {
            for (const auto &item : items)
            {
                const int apart = std::abs(item.first - distance);
                if (apart < ItemUnits || (ring && length - apart < ItemUnits))
                {
                    return false;
                }
            }
            return true;
        }

        bool StandsStill(int near, int far) const
        {
            PlainBelt next = *this;
            next.Advance();
            bool any = false;
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                if (items[i].first >= near && items[i].first <= far)
                {
                    any = true;
                    if (ring || next.items[i].first != items[i].first)
                    {
                        return false;
                    }
                }
            }
            return any;
        }

        void Insert(int distance, ItemID item)
        {
            const auto place = std::find_if(items.begin(), items.end(),
                                            [distance](const auto &other) { return other.first > distance; });
            items.insert(place, {distance, item});
        }
    };

    std::vector<std::pair<int, ItemID>> ItemsOf(const BeltLine &line)
    {
        std::vector<std::pair<int, ItemID>> items;
        line.ForEachItem([&](int distance, ItemID item) { items.push_back({distance, item}); });
        return items;
    }

    bool PutOn(BeltLine &line, int distance, ItemID item)
    {
        const BeltLine::Room room = line.FindRoom(distance);
        if (room.fits)
        {
            line.Insert(room, distance, item);
        }
        return room.fits;
    }

    void CompareWithPlainBelt(bool ring)
    {
        for (unsigned seed = 1; seed <= 60; ++seed)
        {
            CAPTURE(seed);
            std::mt19937 random(seed);
            const auto pick = [&random](int from, int to)
            {
                return from + static_cast<int>(random() % (to - from + 1));
            };
            const int speeds[] = {1, 4, 5, 12, 30, 60};
            const int speed = speeds[random() % 6];
            const int length = TileUnits * pick(ring ? 4 : 1, 9);
            const int busy = pick(1, 100);
            BeltLine line(length, speed, ring);
            PlainBelt plain{length, speed, ring, {}};
            for (int step = 0; step < 3000; ++step)
            {
                line.Advance();
                plain.Advance();
                if (pick(1, 100) <= busy)
                {
                    const int distance = pick(0, 3) == 0 ? length : pick(0, length);
                    const auto item = static_cast<ItemID>(pick(1, 5));
                    const bool fits = plain.Fits(distance);
                    REQUIRE(PutOn(line, distance, item) == fits);
                    if (fits)
                    {
                        plain.Insert(distance, item);
                    }
                }
                REQUIRE(line.FrontAtEnd() == (!ring && !plain.items.empty() && plain.items.front().first == 0));
                if (line.FrontAtEnd() && pick(1, 100) > busy)
                {
                    REQUIRE(line.PopFront() == plain.items.front().second);
                    plain.items.erase(plain.items.begin());
                }
                if (pick(1, 100) > 90)
                {
                    // As an arm does: the first item of a kind that is further back than some place
                    const int past = pick(-1, length);
                    const auto kind = static_cast<ItemID>(pick(1, 5));
                    const auto wanted = std::find_if(plain.items.begin(), plain.items.end(), [&](const auto &item)
                                                     { return item.first > past && item.second == kind; });
                    const BeltLine::Found found = line.FindItem(past, [kind](ItemID item) { return item == kind; });
                    REQUIRE(found.found == (wanted != plain.items.end()));
                    if (found.found)
                    {
                        REQUIRE(found.distance == wanted->first);
                        REQUIRE(line.ItemAt(found.index) == kind);
                        const BeltLine::Stretch room = line.Take(found);
                        plain.items.erase(wanted);
                        for (int at = 0; at <= length; at += 15)
                        {
                            const bool inside = (at >= room.near && at <= room.far) ||
                                                (ring && (at + length <= room.far || at - length >= room.near));
                            REQUIRE((!inside || plain.Fits(at)));
                        }
                        REQUIRE(room.near <= found.distance);
                        REQUIRE(room.far >= found.distance);
                    }
                }
                REQUIRE(ItemsOf(line) == plain.items);
                const int near = pick(-TileUnits, length);
                const int far = near + pick(0, TileUnits);
                REQUIRE(line.StandsStill({near, far}) == plain.StandsStill(near, far));
                REQUIRE(std::string(line.FindMistake()).empty());
            }
        }
    }
} // namespace

TEST_CASE("BeltLine: moves items exactly as a belt that moves each one by itself")
{
    CompareWithPlainBelt(false);
}

TEST_CASE("BeltLine: a ring moves items exactly as a ring that moves each one by itself")
{
    CompareWithPlainBelt(true);
}

TEST_CASE("BeltLine: a full ring keeps turning")
{
    BeltLine ring(TileUnits * 4, 4, true);
    for (int i = 0; i < 16; ++i)
    {
        REQUIRE(PutOn(ring, i * ItemUnits, static_cast<ItemID>(i + 1)));
    }
    CHECK_MESSAGE(ring.FindRoom(30).wait == BeltLine::Never, "no gap will ever come by");
    for (int step = 0; step < TileUnits; ++step)
    {
        ring.Advance();
    }
    CHECK_MESSAGE(ring.Front() == 1, "once round");
    CHECK(ring.Count() == 16);
}

TEST_CASE("BeltLine: a line whose items all stand still has nothing to do")
{
    BeltLine line(TileUnits, 4, false);
    REQUIRE(PutOn(line, TileUnits, 1));
    REQUIRE(PutOn(line, TileUnits - ItemUnits, 2));
    CHECK(line.CanMove());
    for (int step = 0; step < TileUnits; ++step)
    {
        line.Advance();
    }
    CHECK_FALSE(line.CanMove());
    line.PopFront();
    CHECK_MESSAGE(line.CanMove(), "the next item moves up");
}

TEST_CASE("BeltLine: the wait for room is never too long")
{
    // Whoever waits sleeps until the last item has traveled that far, so an earlier gap would be missed.
    for (const bool ring : {false, true})
    {
        for (unsigned seed = 1; seed <= 200; ++seed)
        {
            CAPTURE(ring);
            CAPTURE(seed);
            std::mt19937 random(seed);
            const int length = TileUnits * 6;
            BeltLine line(length, 4, ring);
            for (int tries = 0; tries < 40; ++tries)
            {
                PutOn(line, static_cast<int>(random() % (length + 1)), 1);
            }
            const int place = ItemUnits + static_cast<int>(random() % (length - ItemUnits + 1));
            const BeltLine::Room room = line.FindRoom(place);
            if (room.fits)
            {
                continue;
            }
            const std::uint64_t start = line.Travel();
            for (int step = 0; step < length / 4; ++step)
            {
                line.Advance();
                if (line.FrontAtEnd() && random() % 3 == 0)
                {
                    line.PopFront();
                }
                if (line.FindRoom(place).fits)
                {
                    CHECK_MESSAGE(line.Travel() - start >= room.wait, "found room before the wait was over");
                    break;
                }
            }
        }
    }
}
