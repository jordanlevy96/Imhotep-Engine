/** @file DrawPlanTests.cpp Which objects share a draw call, and in what order they are drawn. */

#include "systems/DrawPlan.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace
{
    // The plan only compares addresses, so any will do.
    const char ADDRESSES[4] = {};
    const Shader *const LIT = reinterpret_cast<const Shader *>(&ADDRESSES[0]);
    const Shader *const PLAIN = reinterpret_cast<const Shader *>(&ADDRESSES[1]);
    const Mesh *const CUBE = reinterpret_cast<const Mesh *>(&ADDRESSES[2]);
    const Mesh *const BALL = reinterpret_cast<const Mesh *>(&ADDRESSES[3]);

    DrawItem Solid(const Shader *shader, const Mesh *mesh, EntityID light = ENTITY_NULL)
    {
        DrawItem item;
        item.shader = shader;
        item.mesh = mesh;
        item.light = light;
        return item;
    }

    DrawItem SeeThrough(const Shader *shader, const Mesh *mesh)
    {
        DrawItem item = Solid(shader, mesh);
        item.solid = false;
        return item;
    }

    /// The items of each batch, by index
    std::vector<std::vector<std::size_t>> Batches(const std::vector<DrawItem> &items)
    {
        DrawPlan plan;
        plan.Build(items);
        std::vector<std::vector<std::size_t>> result;
        for (const DrawBatch &batch : plan.Batches())
        {
            const auto first = plan.Order().begin() + static_cast<std::ptrdiff_t>(batch.first);
            result.emplace_back(first, first + static_cast<std::ptrdiff_t>(batch.count));
        }
        return result;
    }

    using Expected = std::vector<std::vector<std::size_t>>;
}

TEST_CASE("Alike solid objects share a batch wherever they stand in the list")
{
    CHECK(Batches({Solid(LIT, CUBE), Solid(LIT, BALL), Solid(LIT, CUBE), Solid(PLAIN, CUBE), Solid(LIT, BALL)}) ==
          Expected{{0, 2}, {1, 4}, {3}});
}

TEST_CASE("Thousands of alike objects take one batch")
{
    const std::vector<DrawItem> items(5000, Solid(LIT, CUBE, 7));
    const auto batches = Batches(items);
    REQUIRE(batches.size() == 1);
    CHECK(batches[0].size() == 5000);
    CHECK(std::is_sorted(batches[0].begin(), batches[0].end()));
}

TEST_CASE("Objects under different lights don't share a batch")
{
    CHECK(Batches({Solid(LIT, CUBE, 1), Solid(LIT, CUBE, 2), Solid(LIT, CUBE), Solid(LIT, CUBE, 1)}) ==
          Expected{{0, 3}, {1}, {2}});
}

TEST_CASE("See-through objects come last and keep their order")
{
    // 0 and 5 are alike, but 2 was made between them and may be seen through 5.
    CHECK(Batches({SeeThrough(LIT, CUBE), Solid(LIT, CUBE), SeeThrough(LIT, BALL), Solid(LIT, CUBE),
                   SeeThrough(LIT, BALL), SeeThrough(LIT, CUBE)}) == Expected{{1, 3}, {0}, {2, 4}, {5}});
}

TEST_CASE("A see-through object never joins a batch of solid ones")
{
    CHECK(Batches({Solid(LIT, CUBE), SeeThrough(LIT, CUBE)}) == Expected{{0}, {1}});
}

TEST_CASE("An object with its own uniforms is drawn alone")
{
    DrawItem own = Solid(LIT, CUBE);
    own.alone = true;
    CHECK(Batches({Solid(LIT, CUBE), own, own, Solid(LIT, CUBE)}) == Expected{{0, 3}, {1}, {2}});
}

TEST_CASE("A plan can be built again, also with nothing to draw")
{
    DrawPlan plan;
    plan.Build({Solid(LIT, CUBE), Solid(LIT, BALL)});
    plan.Build({Solid(LIT, BALL)});
    REQUIRE(plan.Batches().size() == 1);
    CHECK(plan.Order() == std::vector<std::size_t>{0});
    plan.Build({});
    CHECK(plan.Batches().empty());
    CHECK(plan.Order().empty());
}
