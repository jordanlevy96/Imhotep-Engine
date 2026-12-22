/**
 * @file Registry.h
 * @brief Entity Component System (ECS) registry with SparseSet storage
 *
 * Custom SparseSet component storage with hierarchical parent/child relationships.
 * Implementation: See src/controllers/Registry.cpp
 */

#pragma once

#include "components/HierarchyComponent.h"
#include "components/Lighting.h"
#include "components/RenderComponent.h"
#include "components/ScriptComponent.h"
#include "components/Transform.h"
#include "components/Tween.h"
#include "components/WorldTransform.h"

#include <yaml-cpp/yaml.h>
#include <stdexcept>
#include <vector>

/// Entity unique identifier (size_t index)
typedef size_t EntityID;

/// Null entity ID constant (used for invalid/unselected entities)
static const EntityID ENTITY_NULL = static_cast<EntityID>(-1);

/**
 * @brief Cache-friendly sparse set for component storage
 *
 * Provides O(1) add/remove/lookup with dense iteration.
 * Uses two arrays: sparse (EntityID → index) and dense (contiguous components).
 *
 * **Performance:**
 * - AddComponent: O(1) amortized
 * - GetComponent: O(1)
 * - RemoveComponent: O(1) with swap-and-pop
 * - Iteration: Cache-friendly dense array
 *
 * @tparam T Component type to store
 */
template <typename T>
struct SparseSet
{
public:
    ~SparseSet<T>()
    {
        sparse.clear();
        dense.clear();
        entities.clear();
    };

    /**
     * @brief Add component to entity
     * @param entity Entity ID to attach component to
     * @param component Component data to store
     * @note Automatically grows sparse array if needed
     */
    void AddComponent(EntityID entity, T &component)
    {
        while (entity >= maxEntities)
        {
            maxEntities *= 2; // Double the maxEntities until it can accommodate the new one
            sparse.resize(maxEntities, -1);
        }

        // Registration is an upsert: an entity can have at most one component
        // of a given type, so replace the existing value without changing the
        // dense iteration order.
        if (HasComponent(entity))
        {
            dense[sparse[entity]] = component;
            return;
        }

        dense.push_back(component);
        sparse[entity] = dense.size() - 1;
        entities.push_back(entity);
    }

    /**
     * @brief Get component for entity
     * @param entity Entity ID
     * @return Reference to component data
     * @warning No bounds checking - ensure HasComponent() first
     */
    T &GetComponent(EntityID entity)
    {
        return dense[sparse[entity]];
    }

    /**
     * @brief Remove component from entity
     * @param entity Entity ID
     * @note Uses swap-and-pop for O(1) removal
     */
    void RemoveComponent(EntityID entity)
    {
        // Check if the entity is present
        if (sparse.size() <= entity || sparse[entity] >= dense.size())
            return;

        // Swap-and-pop to maintain dense packing
        size_t indexToRemove = sparse[entity];
        EntityID lastEntity = entities.back();

        // Move last element to removed position
        dense[indexToRemove] = std::move(dense.back());
        entities[indexToRemove] = lastEntity;

        // Update sparse mapping for moved entity
        sparse[lastEntity] = indexToRemove;
        sparse[entity] = static_cast<size_t>(-1);

        // Remove last elements
        dense.pop_back();
        entities.pop_back();
    }

    /**
     * @brief Check if entity has this component
     * @param entity Entity ID
     * @return true if component exists
     */
    bool HasComponent(EntityID entity) const
    {
        return entity < sparse.size() &&
               sparse[entity] != static_cast<size_t>(-1) &&
               sparse[entity] < dense.size();
    }

    /**
     * @brief Get a copy of all entities with this component
     * @return Snapshot vector of EntityIDs
     * @note Copies the list. Hot loops should use Entities() / Dense() or Registry::ForEach().
     */
    std::vector<EntityID> GetEntities() { return entities; };

    /**
     * @brief Entity IDs in dense order, parallel to Dense()
     * @return Reference to the internal list (no copy); Entities()[i] owns Dense()[i]
     */
    const std::vector<EntityID> &Entities() const { return entities; }

    /**
     * @brief Components in dense (iteration) order
     * @return Reference to the packed component array
     * @warning Adding a component of this type may reallocate the array
     */
    std::vector<T> &Dense() { return dense; }
    const std::vector<T> &Dense() const { return dense; }

    /**
     * @brief Number of components stored
     */
    size_t Size() const { return dense.size(); }

private:
    size_t maxEntities = 100;  ///< Dynamic capacity (doubles as needed)

    std::vector<size_t> sparse = std::vector<size_t>(maxEntities, -1);  ///< EntityID → dense index
    std::vector<T> dense;           ///< Contiguous component storage
    std::vector<size_t> entities;   ///< Parallel array: dense index → EntityID
};

/**
 * @brief Entity Component System registry singleton
 *
 * Manages entity lifecycle and component storage using SparseSet.
 * All entities automatically get a Transform component.
 *
 * **Supported components:**
 * - Transform (position, rotation, scale)
 * - RenderComponent (mesh, shader, material)
 * - ScriptComponent (Lua/Python behaviors)
 * - HierarchyComponent (parent/child relationships)
 * - Tween (animation/interpolation)
 * - Lighting (light properties)
 *
 * **Usage:**
 * @code
 * auto& reg = Registry::GetInstance();
 * EntityID entity = reg.RegisterEntity("player");
 * RenderComponent rc = { ... };
 * reg.RegisterComponent(entity, rc);
 * @endcode
 */
class Registry
{
public:
    /**
     * @brief Get singleton instance
     * @return Reference to Registry singleton
     */
    static Registry &GetInstance()
    {
        static Registry instance;
        return instance;
    }

    /**
     * @brief Cleanup all entities and components
     */
    void Shutdown();

    /**
     * @brief Register new entity with auto-generated name
     * @param parent Parent entity ID (default: none)
     * @return New entity ID
     * @note Automatically creates Transform component
     */
    EntityID RegisterEntity(EntityID parent = -1);

    /**
     * @brief Register new entity with name
     * @param name Entity name for lookup
     * @param parent Parent entity ID (default: none)
     * @return New entity ID
     */
    EntityID RegisterEntity(const std::string &name, EntityID parent = -1);

    /**
     * @brief Find entity by name
     * @param name Entity name
     * @return EntityID or -1 if not found
     */
    EntityID GetEntityByName(const std::string &name);

    /**
     * @brief Get entity name by ID
     * @param id Entity ID
     * @return Entity name
     */
    const std::string& GetEntityName(EntityID id) const;

    /**
     * @brief Set entity name
     * @param id Entity ID
     * @param name New entity name
     */
    void SetEntityName(EntityID id, const std::string& name);

    /**
     * @brief Get total entity count
     * @return Number of registered entities
     */
    size_t GetEntityCount() const;

    /**
     * @brief Check whether an entity ID currently refers to a live entity
     */
    bool IsEntityAlive(EntityID id) const;

    /**
     * @brief Get all entity IDs
     * @return Vector of all entity IDs
     * @note Useful for editor scene tree population
     */
    std::vector<EntityID> GetAllEntities() const;

    /**
     * @brief Destroy entity and remove all components
     * @param id Entity ID to destroy
     */
    void DestroyEntity(EntityID id);

    /**
     * @brief Load scene from YAML file
     * @param src Path to scene YAML file
     * @return true if loaded successfully
     */
    bool LoadScene(const std::string &src);

    /**
     * @brief Register component by entity name
     * @tparam T Component type
     * @param name Entity name
     * @param comp Component data
     */
    template <typename T>
    void RegisterComponent(const std::string &name, T &comp)
    {
        EntityID id = GetEntityByName(name);
        if (!IsEntityAlive(id))
        {
            throw std::out_of_range("Cannot register component for unknown entity: " + name);
        }
        RegisterComponent(id, comp);
    }

    /**
     * @brief Register component by entity ID
     * @tparam T Component type
     * @param id Entity ID
     * @param comp Component data
     */
    template <typename T>
    void RegisterComponent(EntityID id, T &comp)
    {
        if (!IsEntityAlive(id))
        {
            throw std::out_of_range("Cannot register component for dead or unknown entity");
        }
        auto &componentSet = GetComponentSet<T>();
        componentSet.AddComponent(id, comp);
    }

    /**
     * @brief Check if entity has component
     * @tparam T Component type
     * @param id Entity ID
     * @return true if component exists
     */
    template <typename T>
    bool HasComponent(EntityID id)
    {
        if (!IsEntityAlive(id))
        {
            return false;
        }
        auto &componentSet = GetComponentSet<T>();
        return componentSet.HasComponent(id);
    }

    /**
     * @brief Get component from entity
     * @tparam T Component type
     * @param id Entity ID
     * @return Reference to component
     * @warning No bounds check - ensure HasComponent() first
     */
    template <typename T>
    T &GetComponent(EntityID id)
    {
        if (!IsEntityAlive(id))
        {
            throw std::out_of_range("Cannot access component for dead or unknown entity");
        }
        SparseSet<T> &components = GetComponentSet<T>();
        if (!components.HasComponent(id))
        {
            throw std::out_of_range("Entity does not have the requested component");
        }
        T &component = components.GetComponent(id);
        return component;
    }

    /**
     * @brief Call fn(EntityID, T&) for every live entity that has a T
     *
     * Walks the packed component array in order, with no ID-list copy and no
     * per-entity lookup. Safe for callbacks that change the registry:
     * - Entities destroyed during the loop are dead at once (IsEntityAlive,
     *   HasComponent and GetEntityByName see that) and are skipped; their
     *   components are removed when the outermost loop ends.
     * - Components added during the loop are visited on the next call.
     *
     * @tparam T Component type to iterate
     * @param fn Callable taking (EntityID, T&)
     * @warning The T& is valid until fn adds a T to any entity (the array may grow).
     *          Re-fetch by ID after a callback that can do that.
     */
    template <typename T, typename Fn>
    void ForEach(Fn &&fn)
    {
        IterationScope scope(*this);
        SparseSet<T> &set = GetComponentSet<T>();
        const size_t count = set.Size();
        for (size_t index = 0; index < count && index < set.Size(); ++index)
        {
            const EntityID id = set.Entities()[index];
            if (!IsEntityAlive(id))
            {
                continue;
            }
            fn(id, set.Dense()[index]);
        }
    }

    /**
     * @brief Defers component removal of destroyed entities while alive
     *
     * Registry::ForEach opens one. Open one around any other loop over
     * Entities()/Dense() whose body may destroy entities. Scopes nest; queued
     * removals run when the outermost scope closes.
     */
    class IterationScope
    {
    public:
        explicit IterationScope(Registry &registry) : m_registry(registry) { ++m_registry.m_iterationDepth; }
        ~IterationScope()
        {
            if (--m_registry.m_iterationDepth == 0)
            {
                m_registry.FlushPendingDestroys();
            }
        }
        IterationScope(const IterationScope &) = delete;
        IterationScope &operator=(const IterationScope &) = delete;

    private:
        Registry &m_registry;
    };

    /**
     * @brief Number of destroyed entities whose components await removal
     * @return 0 outside an IterationScope
     */
    size_t GetPendingDestroyCount() const { return m_pendingDestroys.size(); }

    /**
     * @brief Get component storage for type
     * @tparam T Component type
     * @return Reference to SparseSet<T>
     */
    template <typename T>
    SparseSet<T> &GetComponentSet();

    std::vector<std::string> entityNames;  ///< Entity name lookup table

    /**
     * @brief Create RenderComponent from shader/mesh paths (Lua helper)
     * @param shaderSrc Path to shader file
     * @param meshSrc Path to mesh file
     * @return Shared pointer to RenderComponent
     */
    static std::shared_ptr<RenderComponent> CreateRenderComponent(const std::string &shaderSrc, const std::string &meshSrc);

    /**
     * @brief Attach a Lighting component that references a named light entity
     * @param entity Entity to light
     * @param lightName Name of the live light entity
     * @return false (and nothing attached) if no live entity has that name
     */
    static bool AttachLighting(EntityID entity, const std::string &lightName);

    /**
     * @brief Create cube entity (Lua helper)
     * @param cubeComp RenderComponent for cube
     * @param pos Position vector
     * @param color Color vector
     * @param lightName Name of the light entity the cube is lit by (unlit if not found)
     */
    static void CreateCube(std::shared_ptr<RenderComponent> cubeComp, glm::vec3 pos, glm::vec3 color,
                           const std::string &lightName);

    /**
     * @brief Attach Lua script to entity
     * @param entityId Entity ID
     * @param name Script name
     * @param luaClass Lua class table
     */
    static void AttachScript(EntityID entityId, const std::string &name, sol::table luaClass);

#ifdef USE_PYTHON_SCRIPTING
    /**
     * @brief Attach Python script to entity
     * @param entityId Entity ID
     * @param name Script name
     * @param pythonClass Python class object
     */
    static void AttachScript(EntityID entityId, const std::string &name, py::object pythonClass);
#endif

private:
    EntityID i = 0;  ///< Next entity ID counter
    std::vector<bool> entityAlive; ///< EntityID -> current liveness
    size_t m_iterationDepth = 0;                ///< Open IterationScopes
    std::vector<EntityID> m_pendingDestroys;    ///< Dead entities whose components are not yet removed

    /// Remove every component of a (dead) entity from storage
    void RemoveAllComponents(EntityID id);

    /// Remove components of entities destroyed inside an IterationScope
    void FlushPendingDestroys();
    Registry(){};
    Registry(Registry const &) = delete;
    void operator=(Registry const &) = delete;

    SparseSet<HierarchyComponent> HierarchyComponents;  ///< Parent/child relationships
    SparseSet<Lighting> LightingComponents;             ///< Light properties
    SparseSet<RenderComponent> RenderComponents;        ///< Mesh/shader/material
    SparseSet<ScriptComponent> ScriptComponents;        ///< Lua/Python behaviors
    SparseSet<Transform> TransformComponents;           ///< Position/rotation/scale
    SparseSet<Tween> TweenComponents;                   ///< Animation tweens
    SparseSet<WorldTransform> WorldTransformComponents; ///< Computed world matrices
};
