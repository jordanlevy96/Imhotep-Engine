/** @file SpritePlan.cpp Places, sorts and groups the pictures of a scene. */

#include "systems/SpritePlan.h"

#include <algorithm>
#include <numeric>

SpriteQuad SpriteQuad::Place(const SpriteSettings &sprite, const glm::ivec2 &frameSize, const glm::mat4 &world,
                             const glm::vec3 &cameraRight, const glm::vec3 &cameraUp)
{
    const glm::vec2 size = glm::vec2(frameSize) / sprite.pixelsPerUnit;
    SpriteQuad quad;
    if (sprite.facing == SpriteFacing::Ground)
    {
        // Seen from above with -Z up, the picture reads as in a paint program.
        quad.right = glm::vec3(world[0]) * size.x;
        quad.up = -glm::vec3(world[2]) * size.y;
    }
    else
    {
        quad.right = cameraRight * size.x * glm::length(glm::vec3(world[0]));
        quad.up = cameraUp * size.y * glm::length(glm::vec3(world[1]));
    }
    quad.corner = glm::vec3(world[3]) - quad.right * sprite.pivot.x - quad.up * sprite.pivot.y;
    if (sprite.flip)
    {
        // Mirrored around the pivot, so that a figure turns around on the spot.
        quad.corner += quad.right * 2.0f * sprite.pivot.x;
        quad.right = -quad.right;
    }
    return quad;
}

void SpritePlan::Build(const std::vector<SpriteItem> &items)
{
    m_order.resize(items.size());
    std::iota(m_order.begin(), m_order.end(), std::size_t{0});
    std::sort(m_order.begin(), m_order.end(), [&](std::size_t a, std::size_t b)
    {
        const SpriteItem &one = items[a];
        const SpriteItem &other = items[b];
        if (one.layer != other.layer)
        {
            return one.layer < other.layer;
        }
        if (one.facing != other.facing)
        {
            return one.facing == SpriteFacing::Ground;
        }
        return one.distance != other.distance ? one.distance > other.distance : a < b;
    });

    m_batches.clear();
    m_slots.clear();
    for (std::size_t i = 0; i < m_order.size(); ++i)
    {
        const SpriteSheet *sheet = items[m_order[i]].sheet;
        const auto slotIn = [&](const Batch &batch)
        {
            const auto end = batch.sheets.begin() + batch.sheetCount;
            return static_cast<std::size_t>(std::find(batch.sheets.begin(), end, sheet) - batch.sheets.begin());
        };
        std::size_t slot = m_batches.empty() ? MaxSheets : slotIn(m_batches.back());
        if (slot == MaxSheets)
        {
            m_batches.emplace_back();
            m_batches.back().first = i;
            slot = 0;
        }
        Batch &batch = m_batches.back();
        if (slot == batch.sheetCount)
        {
            batch.sheets[batch.sheetCount++] = sheet;
        }
        m_slots.push_back(slot);
        ++batch.count;
    }
}
