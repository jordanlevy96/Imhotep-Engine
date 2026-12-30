/** @file ScriptPreview.cpp Reads scripts' settings and shows in the editor what scripts offer a preview of. */
#include "editor/ScriptPreview.h"

#include "components/Lighting.h"
#include "controllers/Game.h"
#include "controllers/ScriptManager.h"
#include "systems/RenderSystem.h"
#include "systems/SceneModule.h"
#include "systems/ScriptFields.h"
#include "systems/SkyBackgroundRenderer.h"
#include "systems/TiledBackgroundRenderer.h"
#include "util/Logger.h"
#include "util/Shader.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <set>
#include <stdexcept>

namespace
{
    /// The first line of a Lua error.
    std::string Reason(const sol::protected_function_result &result)
    {
        const sol::error error = result;
        const std::string text = error.what();
        return text.substr(0, text.find('\n'));
    }

    /// Puts a camera in the game's place while a preview runs, for the functions that ask the game for it.
    struct GameCamera
    {
        Camera *before = Game::GetInstance().cam;
        explicit GameCamera(Camera &camera) { Game::GetInstance().cam = &camera; }
        ~GameCamera() { Game::GetInstance().cam = before; }
    };
}

ScriptPreview::Script ScriptPreview::Load(const std::string &object, const YAML::Node &component,
                                          const std::string &resourceRoot)
{
    Script script;
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    script.environment = sol::environment(lua, sol::create);
    for (const char *name : {"assert", "error", "getmetatable", "ipairs", "math", "next", "pairs", "pcall", "rawget",
                             "rawset", "select", "setmetatable", "string", "table", "tonumber", "tostring", "type"})
    {
        script.environment[name] = lua[name];
    }
    const std::string path = resourceRoot + "/" + component["script"].as<std::string>("");
    const auto result = lua.safe_script_file(path, script.environment, sol::script_pass_on_error);
    if (!result.valid())
    {
        LOG_INFO("[ScriptPreview] {} does not load without its game, so it has no settings here: {}", object, Reason(result));
        return script;
    }
    const sol::object table = script.environment[object];
    if (table.get_type() != sol::type::table)
    {
        return script;
    }
    script.table = table.as<sol::table>();
    script.controls = SettingControl::ReadList(script.table);
    const sol::object preview = script.table["editorPreview"];
    script.preview = preview.get_type() == sol::type::function || (preview.is<bool>() && preview.as<bool>());
    ScriptFields::Apply(script.table, component);
    return script;
}

void ScriptPreview::AddModules(Script &script, const YAML::Node &scene, const std::string &resourceRoot)
{
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    sol::table roles = lua.create_table();
    std::map<std::string, SceneModule> modules;
    for (const auto &path : scene["scripts"])
    {
        const auto file = path.as<std::string>();
        const auto result = lua.safe_script_file(resourceRoot + "/" + file, script.environment, sol::script_pass_on_error);
        if (!result.valid())
        {
            throw std::runtime_error(Reason(result));
        }
        SceneModule module;
        module.name = std::filesystem::path(file).stem().string();
        module.returnValue = result.get<sol::object>();
        module.ExtractContract(lua);
        if (module.HasRole())
        {
            roles[module.roleString] = module.returnValue;
            modules[module.roleString] = module;
        }
    }
    script.environment["SceneModules"] = roles;

    // As SceneLoader does: each module's init(ctx), after those of the modules it requires. The UI is the editor's,
    // so ctx.ui does nothing.
    sol::table context = lua.create_table();
    for (const auto &[role, module] : modules)
    {
        context[role] = module.returnValue;
    }
    context["scene"] = lua.create_table_with("name", scene["name"].as<std::string>(""));
    context["ui"] = lua.create_table_with("setValue", [](const std::string &, const sol::object &) {}, "refresh", []() {});
    context["input"] = lua.create_table_with("isKeyPressed", [](const std::string &) { return false; });
    std::set<std::string> ready;
    const std::function<void(const std::string &)> start = [&](const std::string &role)
    {
        const auto found = modules.find(role);
        if (found == modules.end() || !ready.insert(role).second)
        {
            return;
        }
        for (const std::string &needed : found->second.requires)
        {
            start(needed);
        }
        const sol::table module = found->second.returnValue.as<sol::table>();
        const sol::object init = module["init"];
        if (init.get_type() == sol::type::function)
        {
            const auto result = init.as<sol::protected_function>()(module, context);
            if (!result.valid())
            {
                throw std::runtime_error(Reason(result));
            }
        }
    };
    for (const auto &[role, module] : modules)
    {
        start(role);
    }
}

void ScriptPreview::Run(const std::string &object, Script &script, const YAML::Node &scene, const std::string &resourceRoot,
                        const Surroundings &surroundings)
{
    script.error.clear();
    const sol::object preview = script.table["editorPreview"];
    const sol::object ready = script.table["ready"];
    const sol::object show = preview.get_type() == sol::type::function ? preview : ready;
    if (show.get_type() != sol::type::function)
    {
        return;
    }

    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    Registry &registry = Registry::GetInstance();
    const EntityID first = registry.GetNextEntityID();

    // From here on the script sees the engine's functions, except for what would reach out of the scene view. What it
    // defines still stays in its own environment.
    sol::table stage = lua.create_table();
    stage["SetUIValue"] = [](const std::string &, const sol::object &) {};
    stage["RefreshUI"] = []() {};
    stage["DestroyEntity"] = [first](EntityID id)
    {
        if (id >= first)
        {
            Registry::GetInstance().DestroyEntity(id);
        }
    };
    stage[sol::metatable_key] = lua.create_table_with("__index", lua.globals());
    script.environment[sol::metatable_key] = lua.create_table_with("__index", stage);

    m_camera = Camera(1.0f, 1.0f);
    m_camera.transform.Pos = surroundings.camera;
    const GameCamera camera(m_camera);
    try
    {
        lua.safe_script("if math.randomseed then math.randomseed(1) end"); // The same picture every time.
        const auto place = surroundings.objects.find(object);
        if (place != surroundings.objects.end())
        {
            script.table["__entityId"] = place->second;
        }
        const sol::object requires = ScriptFields::Get(script.table, "_contract.requires");
        if (requires.get_type() == sol::type::table)
        {
            AddModules(script, scene, resourceRoot);
        }
        const auto result = show.as<sol::protected_function>()(script.table);
        if (!result.valid())
        {
            throw std::runtime_error(Reason(result));
        }
    }
    catch (const std::exception &error)
    {
        script.error = error.what();
    }

    for (EntityID id = first; id < registry.GetNextEntityID(); ++id)
    {
        if (!registry.IsEntityAlive(id))
        {
            continue;
        }
        script.created.push_back(id);
        if (script.error.empty() && registry.HasComponent<Lighting>(id) &&
            !registry.IsEntityAlive(registry.GetComponent<Lighting>(id).LightID))
        {
            script.error = "The preview needs an object for its light that this scene doesn't have.";
        }
    }
    if (!script.error.empty())
    {
        DestroyCreated(script); // Half a preview would be misleading.
        LOG_WARNING("[ScriptPreview] {}: {}", object, script.error);
    }
}

void ScriptPreview::DestroyCreated(Script &script)
{
    for (const EntityID id : script.created)
    {
        Registry::GetInstance().DestroyEntity(id);
    }
    script.created.clear();
}

void ScriptPreview::HideBackgrounds()
{
    SkyBackgroundRenderer::GetInstance().SetEnabled(false);
    TiledBackgroundRenderer::GetInstance().SetEnabled(false);
    RenderSystem::SetSkySun(std::nullopt);
}

void ScriptPreview::Clear()
{
    for (auto &[name, script] : m_scripts)
    {
        DestroyCreated(script);
    }
    m_scripts.clear();
    HideBackgrounds();
}

void ScriptPreview::Show(const YAML::Node &scene, const std::string &resourceRoot, const Surroundings &surroundings)
{
    std::map<std::string, Script> scripts;
    std::set<std::string> changed;
    for (const auto &object : scene["scene"]["objects"])
    {
        const auto name = object["name"].as<std::string>();
        for (const auto &component : object["components"])
        {
            if (component["type"].as<std::string>("") != "LuaScript" || scripts.count(name) > 0)
            {
                continue;
            }
            // Objects that were made again have other IDs, and what a preview hung on them went with the old ones.
            const auto place = surroundings.objects.find(name);
            const std::string source = YAML::Dump(component) + "\n" + YAML::Dump(scene["scripts"]) + "\n" +
                                       std::to_string(place == surroundings.objects.end() ? ENTITY_NULL : place->second);
            const auto known = m_scripts.find(name);
            if (known != m_scripts.end() && known->second.source == source)
            {
                scripts.emplace(name, std::move(known->second));
                m_scripts.erase(known);
            }
            else
            {
                Script script = Load(name, component, resourceRoot);
                script.source = source;
                scripts.emplace(name, std::move(script));
                changed.insert(name);
            }
        }
    }

    // What is left in m_scripts was replaced or removed. A removed one may still draw a background, so start over.
    bool removed = false;
    for (auto &[name, old] : m_scripts)
    {
        DestroyCreated(old);
        const auto now = scripts.find(name);
        removed = removed || (old.preview && (now == scripts.end() || !now->second.preview));
    }
    m_scripts = std::move(scripts);
    if (removed)
    {
        Clear();
        Show(scene, resourceRoot, surroundings);
        return;
    }
    for (const std::string &name : changed)
    {
        if (Script &script = m_scripts.at(name); script.preview)
        {
            Run(name, script, scene, resourceRoot, surroundings);
        }
    }
}

bool ScriptPreview::IsShown(const std::string &object) const
{
    const auto found = m_scripts.find(object);
    return found != m_scripts.end() && found->second.preview && found->second.error.empty();
}

std::vector<EntityID> ScriptPreview::GetCreated(const std::string &object) const
{
    const auto found = m_scripts.find(object);
    return found == m_scripts.end() ? std::vector<EntityID>() : found->second.created;
}

std::string ScriptPreview::GetOwner(EntityID entity) const
{
    for (const auto &[name, script] : m_scripts)
    {
        // Ascending, because IDs only go up.
        if (std::binary_search(script.created.begin(), script.created.end(), entity))
        {
            return name;
        }
    }
    return "";
}

std::vector<ScriptPreview::Setting> ScriptPreview::GetSettings(const std::string &object) const
{
    std::vector<Setting> settings;
    const auto found = m_scripts.find(object);
    if (found == m_scripts.end() || found->second.controls.empty())
    {
        return settings;
    }
    const sol::table &script = found->second.table;

    // A script whose values depend on more than its fields says what it uses with settings().
    sol::table values = script;
    const sol::object method = script["settings"];
    if (method.get_type() == sol::type::function)
    {
        const auto result = method.as<sol::protected_function>()(script);
        if (result.valid() && result.get_type() == sol::type::table)
        {
            values = result.get<sol::table>();
        }
    }
    const sol::table authored = script["__sceneFields"];
    for (const auto &control : found->second.controls)
    {
        const sol::object value = ScriptFields::Get(values, control.key);
        settings.push_back(Setting::Of(control,
                                       SettingControl::TextOf(value.valid() ? value : ScriptFields::Get(script, control.key)),
                                       authored.get_or(control.key, false)));
    }
    return settings;
}

std::string ScriptPreview::GetError(const std::string &object) const
{
    const auto found = m_scripts.find(object);
    return found == m_scripts.end() ? "" : found->second.error;
}
