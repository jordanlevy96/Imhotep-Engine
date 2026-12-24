/**
 * @file SparseSetTests.cpp
 * @brief Unit tests for SparseSet<T>, the Registry's component storage
 *
 * Uses only util/SparseSet.h, so it builds without GL, scripting or yaml-cpp.
 */

#include "util/SparseSet.h"

#include <doctest/doctest.h>

namespace
{
struct TestComponent
{
    int value = 0;
    explicit TestComponent(int v = 0) : value(v) {}
};
}

TEST_CASE("SparseSet: add, get and has")
{
    SparseSet<TestComponent> set;
    TestComponent c(42);
    set.AddComponent(0, c);
    CHECK_MESSAGE(set.HasComponent(0), "entity 0 has the component");
    CHECK_MESSAGE(!set.HasComponent(1), "entity 1 does not");
    CHECK_MESSAGE(set.GetComponent(0).value == 42, "value is stored");
    CHECK_MESSAGE(set.Size() == 1, "size is 1");
}

TEST_CASE("SparseSet: adding twice keeps one entry")
{
    SparseSet<TestComponent> set;
    TestComponent first(1), second(2);
    set.AddComponent(3, first);
    set.AddComponent(3, second);
    CHECK_MESSAGE(set.Size() == 1, "second add replaces, not duplicates");
    CHECK_MESSAGE(set.GetComponent(3).value == 2, "replacement value is visible");
}

TEST_CASE("SparseSet: removing keeps the other components")
{
    SparseSet<TestComponent> set;
    TestComponent a(1), b(2), c(3);
    set.AddComponent(0, a);
    set.AddComponent(1, b);
    set.AddComponent(2, c);

    set.RemoveComponent(1);

    CHECK_MESSAGE(!set.HasComponent(1), "removed entity is gone");
    CHECK_MESSAGE(set.HasComponent(0), "others remain");
    CHECK_MESSAGE(set.HasComponent(2), "others remain");
    CHECK_MESSAGE(set.GetComponent(0).value == 1, "entity 0 keeps its value");
    CHECK_MESSAGE(set.GetComponent(2).value == 3, "moved entity keeps its value");
    CHECK_MESSAGE(set.Size() == 2, "size is 2");
}

TEST_CASE("SparseSet: Entities() stays parallel to Dense()")
{
    SparseSet<TestComponent> set;
    for (int id = 0; id < 5; ++id)
    {
        TestComponent comp(id * 10);
        set.AddComponent(static_cast<EntityID>(id), comp);
    }
    set.RemoveComponent(0);
    set.RemoveComponent(3);

    CHECK_MESSAGE(set.Entities().size() == set.Dense().size(), "arrays have the same length");
    for (size_t index = 0; index < set.Size(); ++index)
    {
        const EntityID id = set.Entities()[index];
        CHECK_MESSAGE(set.Dense()[index].value == static_cast<int>(id) * 10, "Entities()[i] owns Dense()[i]");
        CHECK_MESSAGE(&set.GetComponent(id) == &set.Dense()[index], "lookup points into the dense array");
    }
}

TEST_CASE("SparseSet: grows for large entity IDs")
{
    SparseSet<TestComponent> set;
    TestComponent comp(7);
    set.AddComponent(500, comp); // past the initial capacity of 100
    CHECK_MESSAGE(set.HasComponent(500), "entity 500 has the component");
    CHECK_MESSAGE(set.GetComponent(500).value == 7, "value is stored");
    CHECK_MESSAGE(!set.HasComponent(499), "neighbour does not");
}

TEST_CASE("SparseSet: removing an absent component is safe")
{
    SparseSet<TestComponent> set;
    set.RemoveComponent(0);    // empty set
    TestComponent c(1);
    set.AddComponent(0, c);
    set.RemoveComponent(99);   // inside the sparse array, never added
    set.RemoveComponent(5000); // past the sparse array
    CHECK_MESSAGE(set.HasComponent(0), "existing entity is untouched");
    CHECK_MESSAGE(set.Size() == 1, "size is unchanged");
}

TEST_CASE("SparseSet: remove, then add again")
{
    SparseSet<TestComponent> set;
    TestComponent a(1), b(2);
    set.AddComponent(4, a);
    set.RemoveComponent(4);
    CHECK_MESSAGE(!set.HasComponent(4), "removed");
    set.AddComponent(4, b);
    CHECK_MESSAGE(set.HasComponent(4), "re-added with the new value");
    CHECK_MESSAGE(set.GetComponent(4).value == 2, "re-added with the new value");
    CHECK_MESSAGE(set.Size() == 1, "one entry");
}

TEST_CASE("SparseSet: GetEntities() keeps insertion order")
{
    SparseSet<TestComponent> set;
    TestComponent a(10), b(20), c(30);
    set.AddComponent(5, a);
    set.AddComponent(7, b);
    set.AddComponent(9, c);

    const auto ids = set.GetEntities();
    REQUIRE_MESSAGE(ids.size() == 3, "three ids");
    CHECK_MESSAGE(ids[0] == 5, "insertion order before any removal");
    CHECK_MESSAGE(ids[1] == 7, "insertion order before any removal");
    CHECK_MESSAGE(ids[2] == 9, "insertion order before any removal");
}
