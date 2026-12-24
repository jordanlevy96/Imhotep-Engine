/**
 * @file SparseSetTests.cpp
 * @brief Unit tests for SparseSet<T>, the Registry's component storage
 *
 * Uses only util/SparseSet.h, so it builds without GL, scripting or yaml-cpp.
 */

#include "util/SparseSet.h"

#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
int g_passed = 0;
int g_failed = 0;

struct TestComponent
{
    int value = 0;
    explicit TestComponent(int v = 0) : value(v) {}
};

void Require(bool condition, const std::string &message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

void Run(const char *name, void (*fn)())
{
    try
    {
        fn();
        std::cout << "  PASS: " << name << std::endl;
        g_passed++;
    }
    catch (const std::exception &e)
    {
        std::cout << "  FAIL: " << name << " - " << e.what() << std::endl;
        g_failed++;
    }
}

void TestAddGetHas()
{
    SparseSet<TestComponent> set;
    TestComponent c(42);
    set.AddComponent(0, c);
    Require(set.HasComponent(0), "entity 0 has the component");
    Require(!set.HasComponent(1), "entity 1 does not");
    Require(set.GetComponent(0).value == 42, "value is stored");
    Require(set.Size() == 1, "size is 1");
}

void TestUpsertKeepsOneEntry()
{
    SparseSet<TestComponent> set;
    TestComponent first(1), second(2);
    set.AddComponent(3, first);
    set.AddComponent(3, second);
    Require(set.Size() == 1, "second add replaces, not duplicates");
    Require(set.GetComponent(3).value == 2, "replacement value is visible");
}

void TestRemoveSwapAndPop()
{
    SparseSet<TestComponent> set;
    TestComponent a(1), b(2), c(3);
    set.AddComponent(0, a);
    set.AddComponent(1, b);
    set.AddComponent(2, c);

    set.RemoveComponent(1);

    Require(!set.HasComponent(1), "removed entity is gone");
    Require(set.HasComponent(0) && set.HasComponent(2), "others remain");
    Require(set.GetComponent(0).value == 1, "entity 0 keeps its value");
    Require(set.GetComponent(2).value == 3, "moved entity keeps its value");
    Require(set.Size() == 2, "size is 2");
}

void TestEntitiesStayParallelToDense()
{
    SparseSet<TestComponent> set;
    for (int id = 0; id < 5; ++id)
    {
        TestComponent comp(id * 10);
        set.AddComponent(static_cast<EntityID>(id), comp);
    }
    set.RemoveComponent(0);
    set.RemoveComponent(3);

    Require(set.Entities().size() == set.Dense().size(), "arrays have the same length");
    for (size_t index = 0; index < set.Size(); ++index)
    {
        const EntityID id = set.Entities()[index];
        Require(set.Dense()[index].value == static_cast<int>(id) * 10, "Entities()[i] owns Dense()[i]");
        Require(&set.GetComponent(id) == &set.Dense()[index], "lookup points into the dense array");
    }
}

void TestAutoGrow()
{
    SparseSet<TestComponent> set;
    TestComponent comp(7);
    set.AddComponent(500, comp); // past the initial capacity of 100
    Require(set.HasComponent(500), "entity 500 has the component");
    Require(set.GetComponent(500).value == 7, "value is stored");
    Require(!set.HasComponent(499), "neighbour does not");
}

void TestRemoveAbsentIsSafe()
{
    SparseSet<TestComponent> set;
    set.RemoveComponent(0);    // empty set
    TestComponent c(1);
    set.AddComponent(0, c);
    set.RemoveComponent(99);   // inside the sparse array, never added
    set.RemoveComponent(5000); // past the sparse array
    Require(set.HasComponent(0), "existing entity is untouched");
    Require(set.Size() == 1, "size is unchanged");
}

void TestRemoveThenReadd()
{
    SparseSet<TestComponent> set;
    TestComponent a(1), b(2);
    set.AddComponent(4, a);
    set.RemoveComponent(4);
    Require(!set.HasComponent(4), "removed");
    set.AddComponent(4, b);
    Require(set.HasComponent(4) && set.GetComponent(4).value == 2, "re-added with the new value");
    Require(set.Size() == 1, "one entry");
}

void TestGetEntitiesInsertionOrder()
{
    SparseSet<TestComponent> set;
    TestComponent a(10), b(20), c(30);
    set.AddComponent(5, a);
    set.AddComponent(7, b);
    set.AddComponent(9, c);

    const auto ids = set.GetEntities();
    Require(ids.size() == 3, "three ids");
    Require(ids[0] == 5 && ids[1] == 7 && ids[2] == 9, "insertion order before any removal");
}
} // namespace

int main()
{
    std::cout << "--- SparseSet ---" << std::endl;
    Run("AddGetHas", TestAddGetHas);
    Run("UpsertKeepsOneEntry", TestUpsertKeepsOneEntry);
    Run("RemoveSwapAndPop", TestRemoveSwapAndPop);
    Run("EntitiesStayParallelToDense", TestEntitiesStayParallelToDense);
    Run("AutoGrow", TestAutoGrow);
    Run("RemoveAbsentIsSafe", TestRemoveAbsentIsSafe);
    Run("RemoveThenReadd", TestRemoveThenReadd);
    Run("GetEntitiesInsertionOrder", TestGetEntitiesInsertionOrder);

    std::cout << "  Passed: " << g_passed << "  Failed: " << g_failed << std::endl;
    return g_failed > 0 ? 1 : 0;
}
