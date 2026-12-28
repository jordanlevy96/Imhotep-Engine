/**
 * @file DrawPlan.h
 * @brief Which objects can be drawn together, and in what order
 */

#pragma once

#include "util/SparseSet.h"

#include <cstddef>
#include <vector>

class Mesh;
class Shader;

/**
 * @brief What decides whether two objects can share a draw call
 */
struct DrawItem
{
    const Shader *shader = nullptr;
    const Mesh *mesh = nullptr;
    EntityID light = ENTITY_NULL; ///< Light entity that shines on the object, if any
    bool solid = true;            ///< False for see-through objects, whose order shows
    bool alone = false;           ///< Needs a draw call of its own, such as an object with its own uniforms
};

/// Objects to draw in one call: `count` entries of DrawPlan::Order(), from `first`
struct DrawBatch
{
    std::size_t first = 0;
    std::size_t count = 0;
};

/**
 * @brief Sorts objects into batches that each take one draw call
 *
 * Solid objects come first, alike ones together: depth testing makes their order invisible. See-through objects follow
 * in the order given, so only neighbors in that order share a batch.
 *
 * No OpenGL in here. Keep one between frames to reuse its memory.
 */
class DrawPlan
{
public:
    /// Plan these objects, replacing the last plan
    void Build(const std::vector<DrawItem> &items);

    /// Indices of the items given to Build(), batch by batch
    const std::vector<std::size_t> &Order() const { return m_order; }
    const std::vector<DrawBatch> &Batches() const { return m_batches; }

private:
    std::vector<std::size_t> m_order;
    std::vector<DrawBatch> m_batches;
    std::vector<std::size_t> m_batchOf; ///< Batch of each item
};
