/**
 * @file HierarchySystem.cpp
 * @brief Implementation of world transform computation from hierarchy
 */

#include "systems/HierarchySystem.h"
#include "controllers/Registry.h"
#include "components/Transform.h"
#include "components/WorldTransform.h"
#include "components/HierarchyComponent.h"
#include "util/TransformUtils.h"

#include <stdexcept>

static Registry* registry = &Registry::GetInstance();

namespace
{
    /// Component arrays the traversal reads, looked up once per Update.
    struct HierarchyStorage
    {
        SparseSet<Transform>& transforms;
        SparseSet<WorldTransform>& worlds;
        SparseSet<HierarchyComponent>& hierarchy;
    };

    template <typename T>
    T& RequireComponent(SparseSet<T>& set, EntityID entity)
    {
        if (!set.HasComponent(entity))
        {
            throw std::out_of_range("Entity does not have the requested component");
        }
        return set.GetComponent(entity);
    }

    void UpdateSubtree(const HierarchyStorage& storage, EntityID entity, const glm::mat4& parentWorld)
    {
        const Transform& local = RequireComponent(storage.transforms, entity);
        WorldTransform& world = RequireComponent(storage.worlds, entity);
        const HierarchyComponent& hc = RequireComponent(storage.hierarchy, entity);

        // Compute local matrix (T * R * S), then compose: World = ParentWorld * Local
        world.matrix = parentWorld * TransformUtils::calculateMatrix(local);

        // Recursively process children with our world matrix
        for (EntityID child : hc.Children)
        {
            UpdateSubtree(storage, child, world.matrix);
        }
    }
}

void HierarchySystem::Update()
{
    const glm::mat4 identity(1.0f);
    const HierarchyStorage storage{
        registry->GetComponentSet<Transform>(),
        registry->GetComponentSet<WorldTransform>(),
        registry->GetComponentSet<HierarchyComponent>(),
    };

    // Find all root entities (Parent == -1) and process their subtrees
    registry->ForEach<HierarchyComponent>([&](EntityID id, HierarchyComponent& hc)
    {
        // Root entities have Parent == -1 (wraps to size_t max value)
        if (hc.Parent == static_cast<EntityID>(-1))
        {
            UpdateSubtree(storage, id, identity);
        }
    });
}
