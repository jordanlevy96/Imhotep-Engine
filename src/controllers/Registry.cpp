/**
 * @file Registry.cpp
 * @brief Entity-Component-System (ECS) registry with SparseSet component storage
 *
 * Purpose: Central entity database and scene management.
 * Owns entity lifecycle, SparseSet component storage, and scene loading.
 *
 * Entity management:
 * - Hierarchical parent/child relationships via HierarchyComponent
 * - Named entities for easy lookup (entityNames vector)
 * - Script attachment for game logic
 *
 * Scene loading:
 * - YAML format with entities, components, transforms
 * - Recursive hierarchy building
 * - Material and render component creation
 *
 * Integration: Core system used by all gameplay code, editor, and scene loader
 */

#include "controllers/Game.h"
#include "controllers/Registry.h"
#include "controllers/ScriptManager.h"
#include "systems/RenderSystem.h"
#include "systems/SceneCamera.h"
#include "systems/SceneLoader.h"
#include "systems/SceneTransform.h"
#include "systems/ScriptFields.h"
#include "systems/SpriteSystem.h"

#include <iostream>
#include <stdexcept>

Registry &Registry::GetInstance()
{
    static Registry instance;
    return instance;
}

void Registry::Shutdown()
{
    {
        // One scope for the whole teardown: components go once, at the end.
        IterationScope scope(*this);
        for (size_t id = 0; id < entityNames.size(); id++)
        {
            DestroyEntity(id);
        }
    }

    // Called from inside a system loop, components stay queued until that
    // loop ends, so the ID slots must stay too.
    if (m_iterationDepth > 0)
    {
        LOG_WARNING("[Registry] Shutdown inside an iteration scope; entity IDs not reset");
        return;
    }

    // Start the next session (engine restart, test, benchmark run) from ID 0
    // instead of growing the name and liveness tables forever.
    entityNames.clear();
    entityAlive.clear();
    i = 0;
}

EntityID Registry::RegisterEntity(EntityID parent)
{
    std::string name = std::to_string(i);

    return RegisterEntity(name, parent);
}

EntityID Registry::RegisterEntity(const std::string &name, EntityID parent)
{
    entityNames.push_back(name);
    entityAlive.push_back(true);
    Transform t = Transform();
    RegisterComponent(i, t);
    HierarchyComponent hc = HierarchyComponent(parent);
    RegisterComponent(i, hc);
    WorldTransform wt = WorldTransform();
    RegisterComponent(i, wt);
    return i++;
}

void Registry::DestroyEntity(EntityID id)
{
    if (!IsEntityAlive(id))
    {
        return;
    }

    // Component removal waits until the outermost scope closes: the end of
    // this call, or the end of the system loop that called it. That keeps
    // component references and dense indices valid while the hierarchy is
    // unlinked and while a ForEach loop is running.
    IterationScope scope(*this);

    // First, recursively destroy all children
    if (HierarchyComponents.HasComponent(id))
    {
        // Copy children vector since we'll be modifying it during iteration
        std::vector<EntityID> children = HierarchyComponents.GetComponent(id).Children;
        for (EntityID child : children)
        {
            DestroyEntity(child);
        }

        // Remove this entity from parent's children list
        const EntityID parent = HierarchyComponents.GetComponent(id).Parent;
        if (parent != static_cast<EntityID>(-1) && HierarchyComponents.HasComponent(parent))
        {
            HierarchyComponent &parentHc = HierarchyComponents.GetComponent(parent);
            auto it = std::find(parentHc.Children.begin(), parentHc.Children.end(), id);
            if (it != parentHc.Children.end())
            {
                parentHc.Children.erase(it);
            }
        }
    }

    // Dead to callers now; components go when the scope closes.
    entityAlive[id] = false;
    m_pendingDestroys.push_back(id);
}

void Registry::RemoveAllComponents(EntityID id)
{
    HierarchyComponents.RemoveComponent(id);
    LightingComponents.RemoveComponent(id);
    RenderComponents.RemoveComponent(id);
    ScriptComponents.RemoveComponent(id);
    SpriteComponents.RemoveComponent(id);
    TransformComponents.RemoveComponent(id);
    TweenComponents.RemoveComponent(id);
    WorldTransformComponents.RemoveComponent(id);
}

void Registry::FlushPendingDestroys()
{
    // Swap out first: component destructors must not see a half-cleared queue.
    std::vector<EntityID> pending;
    pending.swap(m_pendingDestroys);
    for (EntityID id : pending)
    {
        RemoveAllComponents(id);
    }
}

EntityID Registry::GetEntityByName(const std::string &name)
{
    for (EntityID id = 0; id < entityNames.size(); ++id)
    {
        if (IsEntityAlive(id) && entityNames[id] == name)
        {
            return id;
        }
    }
    return ENTITY_NULL;
}

const std::string &Registry::GetEntityName(EntityID id) const
{
    static const std::string empty = "";
    if (IsEntityAlive(id))
    {
        return entityNames[id];
    }
    return empty;
}

void Registry::SetEntityName(EntityID id, const std::string &name)
{
    if (IsEntityAlive(id))
    {
        entityNames[id] = name;
    }
}

size_t Registry::GetEntityCount() const
{
    return static_cast<size_t>(std::count(entityAlive.begin(), entityAlive.end(), true));
}

bool Registry::IsEntityAlive(EntityID id) const
{
    return id < entityAlive.size() && entityAlive[id];
}

std::vector<EntityID> Registry::GetAllEntities() const
{
    std::vector<EntityID> ids;
    ids.reserve(GetEntityCount());
    for (size_t i = 0; i < entityNames.size(); i++)
    {
        if (IsEntityAlive(i))
        {
            ids.push_back(i);
        }
    }
    return ids;
}

template <>
SparseSet<HierarchyComponent> &Registry::GetComponentSet<HierarchyComponent>()
{
    return HierarchyComponents;
}

template <>
SparseSet<Lighting> &Registry::GetComponentSet<Lighting>()
{
    return LightingComponents;
}

template <>
SparseSet<RenderComponent> &Registry::GetComponentSet<RenderComponent>()
{
    return RenderComponents;
}

template <>
SparseSet<ScriptComponent> &Registry::GetComponentSet<ScriptComponent>()
{
    return ScriptComponents;
}

template <>
SparseSet<Sprite> &Registry::GetComponentSet<Sprite>()
{
    return SpriteComponents;
}

template <>
SparseSet<Transform> &Registry::GetComponentSet<Transform>()
{
    return TransformComponents;
}

template <>
SparseSet<Tween> &Registry::GetComponentSet<Tween>()
{
    return TweenComponents;
}

template <>
SparseSet<WorldTransform> &Registry::GetComponentSet<WorldTransform>()
{
    return WorldTransformComponents;
}

bool Registry::LoadScene(const std::string &src)
{
    const ResourceFolders resources = Game::GetInstance().conf.GetResources();
    const std::string file = resources.Find(src);
    const EntityID firstSceneEntity = i;
    std::string where = file; // Narrowed to the object being created, for error messages.
    auto rollbackSceneEntities = [&]()
    {
        for (EntityID id = firstSceneEntity; id < i; ++id)
        {
            DestroyEntity(id);
        }
    };
    try
    {
        // Use SceneLoader for script loading with contract validation
        SceneLoader sceneLoader;
        if (!sceneLoader.LoadScripts(src))
        {
            LOG_ERROR("Failed to load scene scripts: {}", src);
            return false;
        }

        LOG_DEBUG("[Registry] SceneLoader finished, getting YAML for entities...");

        // Get the parsed YAML from SceneLoader for entity creation
        const YAML::Node &yaml = sceneLoader.GetSceneYAML();

        RenderSystem::SetEnvironment(SceneEnvironment::FromScene(yaml));
        RenderSystem::SetSkySun(std::nullopt); // The scene's own sky says it again.
        if (const auto camera = SceneCamera::FromScene(yaml); camera && Game::GetInstance().cam)
        {
            camera->Apply(*Game::GetInstance().cam);
        }

        LOG_DEBUG("[Registry] Checking for scene objects...");

        if (!yaml["scene"] || !yaml["scene"]["objects"])
        {
            LOG_WARNING("[Registry] No scene objects found in YAML");
            return true; // Not an error, just no entities to create
        }

        const YAML::Node &objectsNode = yaml["scene"]["objects"];
        LOG_DEBUG("[Registry] Found {} scene objects", objectsNode.size());
        for (const auto &objectNode : objectsNode)
        {
            const std::string &name = objectNode["name"].as<std::string>();
            where = file + ", object '" + name + "'";
            EntityID id = RegisterEntity(name);
            SceneTransform::Read(objectNode["transform"], GetComponent<Transform>(id));

            if (objectNode["components"])
            {
                const YAML::Node &componentsNode = objectNode["components"];
                for (const auto &componentNode : componentsNode)
                {
                    const std::string componentType = componentNode["type"].as<std::string>();
                    if (componentType == "Lighting")
                    {
                        const std::string shaderSrc = resources.Find("shaders/" + componentNode["shader"].as<std::string>());
                        const std::string modelSrc = resources.Find("models/" + componentNode["model"].as<std::string>());
                        const std::string &lightName = componentNode["light"].as<std::string>();

                        EntityID light = GetEntityByName(lightName);
                        RenderComponent rc = RenderComponent(shaderSrc, modelSrc);
                        RegisterComponent<RenderComponent>(id, rc);
                        Lighting lightComp = Lighting(light);
                        RegisterComponent<Lighting>(id, lightComp);
                    }
                    else if (componentType == "RenderComponent")
                    {
                        const std::string shaderSrc = resources.Find("shaders/" + componentNode["shader"].as<std::string>());
                        const std::string modelSrc = resources.Find("models/" + componentNode["model"].as<std::string>());
                        RenderComponent rc = RenderComponent(shaderSrc, modelSrc);
                        RegisterComponent<RenderComponent>(id, rc);
                    }
                    else if (componentType == "Sprite")
                    {
                        Sprite sprite = SpriteSystem::Create(resources, SpriteSettings::Read(componentNode));
                        RegisterComponent<Sprite>(id, sprite);
                    }
                    else if (componentType == "LuaScript")
                    {
                        ScriptManager &sm = ScriptManager::GetInstance();
                        // Load the script and call the ready function
                        // Be careful with this ready call, if it relies on stuff that hasn't been initialized yet, it'll fail.

                        const std::string scriptSrc = resources.Find(componentNode["script"].as<std::string>());
                        if (!sm.Run(scriptSrc))
                        {
                            LOG_ERROR("Failed to load Lua component script '{}' for entity '{}'",
                                      scriptSrc, name);
                            return false;
                        }
                        const sol::object scriptGlobal = sm.GetLuaState()[name];
                        if (scriptGlobal.get_type() != sol::type::table)
                        {
                            throw std::runtime_error("'" + scriptSrc + "' defines no global table named '" + name + "'");
                        }
                        sol::table scriptClass = scriptGlobal.as<sol::table>();
                        scriptClass["__entityId"] = id;
                        scriptClass["__entityName"] = name;
                        ScriptFields::Apply(scriptClass, componentNode);

                        ScriptComponent sc = ScriptComponent(name, scriptClass);
                        RegisterComponent<ScriptComponent>(id, sc);
                    }
#ifdef USE_PYTHON_SCRIPTING
                    else if (componentType == "PythonScript")
                    {
                        const std::string &scriptName = componentNode["script"].as<std::string>();
                        ScriptManager &sm = ScriptManager::GetInstance();

                        py::object scriptClass = sm.ImportModule(scriptName);
                        for (const auto &property : componentNode)
                        {
                            std::string key = property.first.as<std::string>();
                            // "type" and "script" are already handled above
                            if (key == "type" || key == "script")
                            {
                                continue;
                            }

                            sm.SetClassAttribute(scriptName, key, property.second.as<std::string>());
                        }
                        ScriptComponent sc = ScriptComponent(name, scriptClass);
                        RegisterComponent<ScriptComponent>(id, sc);
                    }
#endif
                }
            }
        }

        LOG_INFO("Loaded scene: {}", file);
        return true;
    }
    catch (const YAML::Exception &e)
    {
        rollbackSceneEntities();
        LOG_ERROR("Failed to load scene: {} ({})", where, e.what());
        return false;
    }
    catch (const std::exception &e)
    {
        rollbackSceneEntities();
        LOG_ERROR("Failed to load scene: {} ({})", where, e.what());
        return false;
    }
}

void Registry::AttachScript(EntityID entityId, const std::string &name, sol::table luaClass)
{
    ScriptComponent sc = ScriptComponent(name, luaClass);

    Registry *r = &GetInstance();
    r->RegisterComponent<ScriptComponent>(entityId, sc);
}

#ifdef USE_PYTHON_SCRIPTING
void Registry::AttachScript(EntityID entityId, const std::string &name, py::object pythonClass)
{
    ScriptComponent sc = ScriptComponent(name, pythonClass);

    Registry *r = &GetInstance();
    r->RegisterComponent<ScriptComponent>(entityId, sc);
}
#endif

std::shared_ptr<RenderComponent> Registry::CreateRenderComponent(const std::string &shaderSrc, const std::string &meshSrc)
{
    const ResourceFolders resources = Game::GetInstance().conf.GetResources();
    std::string shaderPath = resources.Find("shaders/" + shaderSrc);
    std::string meshPath = resources.Find("models/" + meshSrc);

    std::shared_ptr<RenderComponent> rc = std::make_shared<RenderComponent>(shaderPath, meshPath);

    return rc;
}

bool Registry::AttachLighting(EntityID entity, const std::string &lightName)
{
    Registry *r = &GetInstance();
    EntityID lightID = r->GetEntityByName(lightName);
    if (lightID == ENTITY_NULL)
    {
        LOG_WARNING("[Registry] Light entity '{}' not found; entity {} left unlit", lightName, entity);
        return false;
    }
    Lighting lightComp(lightID);
    r->RegisterComponent<Lighting>(entity, lightComp);
    return true;
}

void Registry::CreateCube(std::shared_ptr<RenderComponent> cubeComp, glm::vec3 pos, glm::vec3 color,
                          const std::string &lightName)
{
    // static reference to registry for Lua binding
    Registry *r = &GetInstance();
    EntityID id = r->RegisterEntity();
    Transform &transform = r->GetComponent<Transform>(id);
    transform.Pos = pos;
    transform.Color = glm::vec4(color, 1.0f);  // Convert vec3 to vec4 with full opacity

    r->RegisterComponent<RenderComponent>(id, *cubeComp);

    AttachLighting(id, lightName);
}
