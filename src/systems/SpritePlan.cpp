/** @file SpritePlan.cpp Places, sorts and groups the pictures of a scene. */

#include "systems/SpritePlan.h"

#include <algorithm>
#include <cmath>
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

std::optional<SpriteQuad> SpriteQuad::PlaceShadow(const SpriteQuad &standing, const SpriteSettings &sprite, const glm::vec3 &sun)
{
    if (sun.y > -1e-3f)
    {
        return std::nullopt;
    }
    const float height = glm::length(standing.up);
    glm::vec3 along = glm::vec3(sun.x, 0.0f, sun.z) * (height / -sun.y);
    const float length = glm::length(along);
    if (length < 0.01f * height)
    {
        return std::nullopt;
    }
    along *= std::min(1.0f, MaxShadow * height / length);

    // Across the picture's width it must reach some way, to the back if the sun leaves it open.
    glm::vec3 back = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), standing.right);
    if (glm::length(back) > 0.0f)
    {
        back = glm::normalize(back) * (sprite.flip ? -1.0f : 1.0f);
        const float reach = glm::dot(along, back);
        const float least = 0.35f * glm::length(along);
        if (std::abs(reach) < least)
        {
            along += back * ((reach < 0.0f ? -least : least) - reach);
        }
    }

    SpriteQuad shadow;
    const glm::vec3 foot = standing.corner + standing.right * sprite.pivot.x + standing.up * sprite.pivot.y;
    shadow.right = standing.right;
    shadow.up = along;
    shadow.corner = foot - shadow.right * sprite.pivot.x - shadow.up * sprite.pivot.y;
    return shadow;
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
        if (one.rank != other.rank)
        {
            return one.rank < other.rank;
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
