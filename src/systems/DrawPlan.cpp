/** @file DrawPlan.cpp Group alike objects so that each group takes one draw call. */

#include "systems/DrawPlan.h"

#include <functional>
#include <unordered_map>

namespace
{
    bool Alike(const DrawItem &a, const DrawItem &b)
    {
        return a.shader == b.shader && a.mesh == b.mesh && a.light == b.light && !a.alone && !b.alone;
    }

    struct ItemHash
    {
        std::size_t operator()(const DrawItem *item) const
        {
            std::size_t hash = std::hash<const void *>()(item->shader);
            hash = hash * 31 + std::hash<const void *>()(item->mesh);
            return hash * 31 + std::hash<EntityID>()(item->light);
        }
    };

    struct ItemsAlike
    {
        bool operator()(const DrawItem *a, const DrawItem *b) const { return Alike(*a, *b); }
    };
}

void DrawPlan::Build(const std::vector<DrawItem> &items)
{
    m_batches.clear();
    m_batchOf.resize(items.size());

    // The last item of the pass is checked first: scenes tend to list alike objects one after another.
    std::unordered_map<const DrawItem *, std::size_t, ItemHash, ItemsAlike> known;
    const DrawItem *last = nullptr;
    std::size_t lastBatch = 0;

    const auto place = [&](std::size_t index, bool onlyNeighbors)
    {
        const DrawItem &item = items[index];
        if (!last || !Alike(*last, item))
        {
            lastBatch = m_batches.size();
            if (!item.alone && !onlyNeighbors)
            {
                lastBatch = known.try_emplace(&item, lastBatch).first->second;
            }
            if (lastBatch == m_batches.size())
            {
                m_batches.emplace_back();
            }
        }
        last = &item;
        m_batchOf[index] = lastBatch;
        ++m_batches[lastBatch].count;
    };

    for (std::size_t i = 0; i < items.size(); ++i)
    {
        if (items[i].solid)
        {
            place(i, false);
        }
    }
    last = nullptr;
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        if (!items[i].solid)
        {
            place(i, true);
        }
    }

    std::size_t first = 0;
    for (DrawBatch &batch : m_batches)
    {
        batch.first = first;
        first += batch.count;
        batch.count = 0; // Counts up again below, as the next free place.
    }
    m_order.resize(items.size());
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        DrawBatch &batch = m_batches[m_batchOf[i]];
        m_order[batch.first + batch.count++] = i;
    }
}
