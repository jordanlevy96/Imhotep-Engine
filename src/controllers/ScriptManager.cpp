/**
 * @file ScriptManager.cpp
 * @brief Lua and Python VM singleton for game scripting
 *
 * Purpose: Provides scripting interface for game logic and UI state.
 * Manages both Lua and Python virtual machines with C++ bindings.
 *
 * Lua bindings:
 * - Entity creation/destruction (Registry)
 * - Input event handling (keyboard, mouse)
 * - Game state management
 * - UI state updates (via LuaUIState)
 *
 * Python bindings:
 * - Data analysis and exports
 * - External tool integration
 *
 * Integration: Used by LuaUIState (shared Lua VM), Game (Tetris logic), Editor
 */

#include "Camera.h"
#include "controllers/Game.h"
#include "controllers/Registry.h"
#include "controllers/ScriptManager.h"
#include "util/Uniform.h"

// Generic engine bindings
#include "components/Tween.h"
#include "components/Lighting.h"
#include "util/SceneTraversal.h"
#include "util/TransformUtils.h"
#include "systems/DataTablesLua.h"
#include "systems/SpriteSystem.h"
#include "systems/ReactiveUI.h"
#include "systems/HTMLRendererMT.h"
#include "systems/TiledBackgroundRenderer.h"
#include "systems/SkyBackgroundRenderer.h"
#include "systems/RenderSystem.h"

#include "controllers/WindowManager.h"
#include "util/PathResolver.h"
#include "util/ScreenToGround.h"
#ifdef IMHOTEP_GRIDSIM
#include "gridsim/GridSimLua.h"
#endif

#include <stdexcept>
#include <iostream>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <variant>
#include <algorithm>
#include <cctype>

namespace
{
    /// Reads the color `{ r = , g = , b = }`, or three numbers, at `key`. What it lacks stays as it was.
    template <typename Color>
    void ReadColor(const sol::table &from, const char *key, Color &color)
    {
        const sol::optional<sol::table> found = from[key];
        if (!found)
        {
            return;
        }
        const char *names[] = {"r", "g", "b"};
        for (int channel = 0; channel < 3; ++channel)
        {
            sol::object value = (*found)[names[channel]];
            if (!value.valid())
            {
                value = (*found)[channel + 1];
            }
            if (value.is<double>())
            {
                color[channel] = static_cast<float>(value.as<double>());
            }
        }
    }

    void GetLuaSourceLocation(sol::state_view lua, std::string &source, int &line)
    {
        source = "?";
        line = 0;
        sol::function getinfo = lua["debug"]["getinfo"];
        if (getinfo.valid())
        {
            sol::table info = getinfo(2, "Sl"); // level 2 = caller, "Sl" = source + line
            if (info.valid())
            {
                sol::optional<std::string> src = info["short_src"];
                sol::optional<int> ln = info["currentline"];
                if (src)
                {
                    source = *src;
                }
                if (ln)
                {
                    line = *ln;
                }
            }
        }
    }

    std::string BuildLuaArgsString(sol::state_view lua, sol::variadic_args args, size_t skipCount)
    {
        std::string output;
        bool first = true;
        size_t index = 0;
        sol::function tostring = lua["tostring"];
        for (auto arg : args)
        {
            if (index++ < skipCount)
            {
                continue;
            }
            if (!first)
            {
                output += "\t";
            }
            first = false;
            sol::object result = tostring(arg);
            if (result.is<std::string>())
            {
                output += result.as<std::string>();
            }
            else
            {
                output += "<unprintable>";
            }
        }
        return output;
    }

    std::string NormalizeLogLevel(std::string level)
    {
        std::transform(level.begin(), level.end(), level.begin(),
                       [](unsigned char c)
                       { return static_cast<char>(std::tolower(c)); });
        return level;
    }

    void LogLuaWithLevel(const std::string &level, const std::string &source, int line, const std::string &message)
    {
        std::string normalized = NormalizeLogLevel(level);
        if (normalized == "tracel3" || normalized == "trace3" || normalized == "trace_l3")
        {
            LOG_TRACE_L3("[Lua] {}:{} - {}", source, line, message);
        }
        else if (normalized == "tracel2" || normalized == "trace2" || normalized == "trace_l2")
        {
            LOG_TRACE_L2("[Lua] {}:{} - {}", source, line, message);
        }
        else if (normalized == "tracel1" || normalized == "trace1" || normalized == "trace_l1" || normalized == "trace")
        {
            LOG_TRACE_L1("[Lua] {}:{} - {}", source, line, message);
        }
        else if (normalized == "debug")
        {
            LOG_DEBUG("[Lua] {}:{} - {}", source, line, message);
        }
        else if (normalized == "warning" || normalized == "warn")
        {
            LOG_WARNING("[Lua] {}:{} - {}", source, line, message);
        }
        else if (normalized == "error")
        {
            LOG_ERROR("[Lua] {}:{} - {}", source, line, message);
        }
        else if (normalized == "critical")
        {
            LOG_CRITICAL("[Lua] {}:{} - {}", source, line, message);
        }
        else
        {
            LOG_INFO("[Lua] {}:{} - {}", source, line, message);
        }
    }
} // namespace

// ============================================================================
// Lua Scripting
// ============================================================================

bool ScriptManager::Run(const std::string &scriptSrc)
{
    sol::protected_function_result result =
        lua.safe_script_file(scriptSrc, sol::script_pass_on_error);
    if (!result.valid())
    {
        sol::error error = result;
        LOG_ERROR("[Lua] Failed to execute '{}': {}", scriptSrc, error.what());
        return false;
    }
    return true;
}

void ScriptManager::CreateList(const std::string &key)
{
    sol::table targetTable = lua.create_table();
    lua[key] = targetTable;
    LOG_DEBUG("Created new Lua table with key '{}'", key);
}

void ScriptManager::AddInputEventToQueue(const InputEvent &event)
{
    LOG_TRACE_L3("Adding input event to Lua queue");
    LOG_TRACE_L3("Event type: {}", static_cast<int>(event.type));
    sol::table luaEvent = lua.create_table();
    luaEvent["type"] = event.type;
    luaEvent["mods"] = event.mods;
    luaEvent["action"] = event.action;

    // Convert std::variant to appropriate Lua type
    std::visit([&](auto &&arg)
               {
        using T = std::decay_t<decltype(arg)>;
        if constexpr (std::is_same_v<T, std::string>) {
            luaEvent["input"] = arg;
        } else if constexpr (std::is_same_v<T, glm::vec2>) {
            sol::table v = lua.create_table();
            v["x"] = arg.x;
            v["y"] = arg.y;
            luaEvent["input"] = v;
        } else if constexpr (std::is_same_v<T, glm::vec3>) {
            sol::table v = lua.create_table();
            v["x"] = arg.x;
            v["y"] = arg.y;
            v["z"] = arg.z;
            luaEvent["input"] = v;
        } else if constexpr (std::is_same_v<T, glm::vec4>) {
            sol::table v = lua.create_table();
            v["x"] = arg.x;
            v["y"] = arg.y;
            v["z"] = arg.z;
            v["w"] = arg.w;
            luaEvent["input"] = v;
        } }, event.input);

    sol::optional<sol::table> queue = lua["EventQueue"];
    if (!queue.has_value())
    {
        LOG_DEBUG("[ScriptManager] EventQueue not ready, dropping input event");
        return;
    }
    queue->add(luaEvent);
    LOG_DEBUG("[ScriptManager] Added input event to Lua EventQueue");
}

void ScriptManager::ProcessInput()
{
    Game &game = Game::GetInstance();

    // Call Lua input handler for game-specific input
    sol::protected_function handleInputFunction; // Protected: see ScriptSystem.cpp.
    sol::table inputModule;
    bool needsSelf = false;

    sol::function globalHandleInput = lua[HANDLE_INPUT_F];
    if (globalHandleInput.valid())
    {
        handleInputFunction = globalHandleInput;
    }
    else
    {
        sol::object modulesObj = lua["SceneModules"];
        if (modulesObj.valid() && modulesObj.get_type() == sol::type::table)
        {
            sol::table modulesTable = modulesObj.as<sol::table>();
            sol::object inputObj = modulesTable["input"];
            if (inputObj.valid() && inputObj.get_type() == sol::type::table)
            {
                inputModule = inputObj.as<sol::table>();
                sol::optional<sol::function> moduleHandle = inputModule["handleInput"];
                if (!moduleHandle.has_value())
                {
                    moduleHandle = inputModule.get<sol::optional<sol::function>>("HandleInput");
                }
                if (moduleHandle.has_value())
                {
                    handleInputFunction = moduleHandle.value();
                    needsSelf = true;
                }
            }
        }
    }

    if (!handleInputFunction.valid())
    {
        // A scene without an input module simply takes no input; one without a handler is a mistake.
        if (inputModule.valid() && !m_warnedNoInputHandler)
        {
            m_warnedNoInputHandler = true;
            LOG_WARNING("[ScriptManager] The scene's input module has no handleInput function; input is ignored");
        }
        return;
    }

    const sol::protected_function_result result = needsSelf ? handleInputFunction(inputModule) : handleInputFunction();
    if (!result.valid())
    {
        const sol::error error = result;
        LOG_ERROR("[ScriptManager] Error calling HandleInput: {}", error.what());
    }
}

namespace LuaBindings
{
    void RegisterEnums(sol::state &lua)
    {
        lua.new_enum("InputTypes",
                     "KEY", InputTypes::Key,
                     "CLICK", InputTypes::Click,
                     "CURSOR", InputTypes::Cursor,
                     "RESIZE", InputTypes::Resize,
                     "SCROLL", InputTypes::Scroll);

        lua.new_enum("CameraDirections",
                     "FORWARD", CameraDirections::FORWARD,
                     "BACK", CameraDirections::BACK,
                     "LEFT", CameraDirections::LEFT,
                     "RIGHT", CameraDirections::RIGHT);

        lua.new_enum("TransitionType",
                     "LINEAR", TransitionType::TRANS_LINEAR,
                     "SINE", TransitionType::TRANS_SINE);

        lua.new_enum("SimulationSpeed",
                     "PAUSED", SimulationSpeed::PAUSED,
                     "SLOW", SimulationSpeed::SLOW,
                     "NORMAL", SimulationSpeed::NORMAL,
                     "FAST", SimulationSpeed::FAST,
                     "FASTER", SimulationSpeed::FASTER,
                     "FASTEST", SimulationSpeed::FASTEST,
                     "UNCAPPED", SimulationSpeed::UNCAPPED);
    }

    void RegisterTypes(sol::state &lua)
    {
        lua.new_usertype<glm::vec2>("vec2",
                                    sol::call_constructor, sol::constructors<glm::vec2(float, float)>(),
                                    "x", &glm::vec2::x,
                                    "y", &glm::vec2::y);

        lua.new_usertype<glm::vec3>("vec3",
                                    sol::call_constructor, sol::constructors<glm::vec3(), glm::vec3(float), glm::vec3(float, float, float)>(),
                                    "x", &glm::vec3::x,
                                    "y", &glm::vec3::y,
                                    "z", &glm::vec3::z);

        lua.new_usertype<glm::vec4>("vec4",
                                    sol::call_constructor, sol::constructors<glm::vec4(), glm::vec4(float), glm::vec4(float, float, float, float)>(),
                                    "x", &glm::vec4::x,
                                    "y", &glm::vec4::y,
                                    "z", &glm::vec4::z,
                                    "w", &glm::vec4::w);

        lua.new_usertype<Transform>("Transform",
                                    "Pos", &Transform::Pos,
                                    "Color", &Transform::Color,
                                    "Scale", &Transform::Scale,
                                    "Rotation", &Transform::Rotation);

        lua.new_usertype<Tween>("Tween",
                                "Start", &Tween::Start,
                                "End", &Tween::End,
                                "Duration", &Tween::Duration,
                                "elapsed", &Tween::elapsed,
                                "isActive", &Tween::isActive);

        lua.new_usertype<Sprite>("Sprite",
                                 "frame", sol::property([](const Sprite &sprite) { return sprite.settings.frame; },
                                                        [](Sprite &sprite, int frame) { sprite.Play(frame, 1, sprite.settings.fps, sprite.settings.loop); }),
                                 "flip", sol::property([](const Sprite &sprite) { return sprite.settings.flip; },
                                                       [](Sprite &sprite, bool flip) { sprite.settings.flip = flip; }),
                                 "layer", sol::property([](const Sprite &sprite) { return sprite.settings.layer; },
                                                        [](Sprite &sprite, int layer) { sprite.settings.layer = layer; }),
                                 "shadow", sol::property([](const Sprite &sprite) { return sprite.settings.shadow; },
                                                         [](Sprite &sprite, float shadow) { sprite.settings.shadow = shadow; }),
                                 "Play", &Sprite::Play,
                                 "IsOver", &Sprite::IsOver);

        // The camera should be constructed before initializing Lua
        lua.new_usertype<Camera>("Camera",
                                 "transform", &Camera::transform,
                                 "fov", &Camera::fov,
                                 "moveSpeed", &Camera::moveSpeed,
                                 "front", &Camera::front,
                                 // casting is necessary here because the function is overloaded, which Lua does not support
                                 "SetPerspective", std::function<void(Camera *, float)>(static_cast<void (Camera::*)(float)>(&Camera::SetPerspective)),
                                 "SetOrthographic", &Camera::SetOrthographic,
                                 "viewHeight", sol::readonly(&Camera::viewHeight),
                                 "Move", &Camera::Move,
                                 "SetYawPitch", &Camera::SetYawPitch,
                                 "RotateByMouse", &Camera::RotateByMouse);

        lua.new_usertype<Game>("Game",
                               "GetInstance", &Game::GetInstance,
                               "delta", &Game::delta,
                               "registry", &Game::registry,
                               "camera", &Game::cam,
                               "conf", &Game::conf,
                               "window", &Game::windowManager,
                               "htmlRenderer", &Game::htmlRenderer,
                               "SetSimulationSpeed", [](Game &game, const sol::object &speed)
                               {
                                   // A misspelled SimulationSpeed name reads as nil; report it instead of guessing.
                                   const int value = speed.is<int>() ? speed.as<int>() : -1;
                                   if (value < static_cast<int>(SimulationSpeed::PAUSED) ||
                                       value > static_cast<int>(SimulationSpeed::UNCAPPED))
                                   {
                                       throw std::invalid_argument("SetSimulationSpeed needs a SimulationSpeed value");
                                   }
                                   game.SetSimulationSpeed(static_cast<SimulationSpeed>(value));
                               },
                               "GetSimulationSpeed", &Game::GetSimulationSpeed,
                               "GetSimulationMultiplier", &Game::GetSimulationMultiplier,
                               "Pause", &Game::Pause,
                               "Resume", &Game::Resume,
                               "TogglePause", &Game::TogglePause,
                               "IsPaused", &Game::IsPaused);

        lua.new_usertype<HTMLRendererMT>("HTMLRendererMT",
                                         "HandleClickEvent", &HTMLRendererMT::HandleClickEvent,
                                         "HandleMouseButtonEvent", &HTMLRendererMT::HandleMouseButtonEvent,
                                         "UpdateHoverState", &HTMLRendererMT::UpdateHoverState,
                                         "SetPixelRatio", &HTMLRendererMT::SetPixelRatio,
                                         "GetPixelRatio", &HTMLRendererMT::GetPixelRatio);

        lua.new_usertype<Config>("Config",
                                 "resPath", &Config::ResourcePath,
                                 "gamePath", sol::readonly(&Config::GamePath),
                                 "findResource", [](const Config &conf, const std::string &name)
                                 { return conf.GetResources().Find(name); });

        lua.new_usertype<WindowManager>("Window",
                                        "GetPixelRatio", &WindowManager::GetPixelRatio,
                                        "SetFullscreen", &WindowManager::SetFullscreen,
                                        "IsFullscreen", &WindowManager::IsFullscreen,
                                        "CloseWindow", &WindowManager::CloseWindow,
                                        "GetSize", &WindowManager::GetSize,
                                        "IsKeyPressed", &WindowManager::IsKeyPressed,
                                        "IsMousePressed", &WindowManager::IsMousePressed,
                                        "GetCursor", &WindowManager::GetCursor);

        lua.new_usertype<Registry>("Registry",
                                   "GetInstance", &Registry::GetInstance,
                                   "GetEntityByName", &Registry::GetEntityByName);

        lua.new_usertype<InputEvent>(
            "InputEvent",
            "type", &InputEvent::type,
            "input", &InputEvent::input,
            "mods", &InputEvent::mods,
            "action", &InputEvent::action);
    }

    void RegisterFunctions(sol::state &lua)
    {
        lua.set_function("CreateRenderComponent", &Registry::CreateRenderComponent);
        lua.set_function("AttachScript", sol::resolve<void(EntityID, const std::string &, sol::table)>(&Registry::AttachScript));
        lua.set_function("CreateCube", &Registry::CreateCube);

        // ====================================================================
        // GENERIC ENGINE BINDINGS - Entity & Component Management
        // ====================================================================

        // Generic UI State Management
        lua.set_function("SetUIValue", [](const std::string &key, sol::object value)
                         {
            ReactiveUI& reactiveUI = ReactiveUI::GetInstance();
            auto luaState = reactiveUI.GetLuaState();
            if (luaState) {
                if (value.is<int>()) {
                    luaState->SetValue(key, value.as<int>());
                } else if (value.is<double>()) {
                    luaState->SetValue(key, value.as<double>());
                } else if (value.is<std::string>()) {
                    luaState->SetValue(key, value.as<std::string>());
                } else if (value.is<bool>()) {
                    luaState->SetValue(key, value.as<bool>());
                }
            } });

        lua.set_function("RefreshUI", []()
                         {
            ReactiveUI& reactiveUI = ReactiveUI::GetInstance();
            HTMLRendererMT& htmlRenderer = HTMLRendererMT::GetInstance();
            htmlRenderer.UpdateHTML(reactiveUI.GetRenderedHTML()); });

        // Entity Management
        lua.set_function("RegisterEntity", sol::overload(
                                               []()
                                               { return Registry::GetInstance().RegisterEntity(); },
                                               [](EntityID parent)
                                               { return Registry::GetInstance().RegisterEntity(parent); }));

        lua.set_function("DestroyEntity", [](EntityID id)
                         { Registry::GetInstance().DestroyEntity(id); });

        // Hierarchy Operations
        lua.set_function("AddChild", &AddChild);
        lua.set_function("GetParent", &GetParent);
        lua.set_function("RemoveChild", &RemoveChild);

        // Component Access
        lua.set_function("GetTransform", [](EntityID id) -> Transform &
                         { return Registry::GetInstance().GetComponent<Transform>(id); });

        lua.set_function("GetTween", [](EntityID id) -> Tween &
                         { return Registry::GetInstance().GetComponent<Tween>(id); });

        // Component Registration
        lua.set_function("RegisterRenderComponent", [](EntityID id, std::shared_ptr<RenderComponent> rc)
                         { Registry::GetInstance().RegisterComponent<RenderComponent>(id, *rc); });

        // Takes the fields of a scene file's Sprite component: { picture = "textures/figure.png", columns = 4 }
        lua.set_function("RegisterSprite", [](EntityID id, sol::table fields)
                         {
            YAML::Node component;
            for (const auto &[key, value] : fields)
            {
                const auto name = key.as<std::string>();
                if (value.get_type() == sol::type::boolean)
                {
                    component[name] = value.as<bool>();
                }
                else if (value.get_type() == sol::type::number)
                {
                    component[name] = value.as<double>();
                }
                else
                {
                    component[name] = value.as<std::string>();
                }
            }
            Sprite sprite = SpriteSystem::Create(Game::GetInstance().conf.GetResources(), SpriteSettings::Read(component));
            Registry::GetInstance().RegisterComponent<Sprite>(id, sprite); });

        lua.set_function("GetSprite", [](EntityID id) -> Sprite &
                         { return Registry::GetInstance().GetComponent<Sprite>(id); });

        lua.set_function("RegisterLighting", [](EntityID id, EntityID lightID)
                         {
            Lighting lightComp = Lighting(lightID);
            Registry::GetInstance().RegisterComponent<Lighting>(id, lightComp); });

        // Transform Operations
        lua.set_function("TranslateEntity", &TransformUtils::translate);
        lua.set_function("RotateEntity", &TransformUtils::rotate);

        // Tween Component Creation (creates tween with C++ move_to function)
        lua.set_function("CreateTweenComponent", [](EntityID id, float duration)
                         {
            Transform& transform = Registry::GetInstance().GetComponent<Transform>(id);
            Tween tween = Tween(&TransformUtils::move_to,
                               transform.Pos,
                               transform.Pos + glm::vec3(0, -2, 0),
                               duration,
                               TransitionType::TRANS_LINEAR);
            Registry::GetInstance().RegisterComponent<Tween>(id, tween); });

        // Utility
        lua.set_function("GetEntityByName", [](const std::string &name) -> EntityID
                         { return Registry::GetInstance().GetEntityByName(name); });

        // ====================================================================
        // Small math/helpers for succinct Lua (game-specific scripts)
        // ====================================================================

        // Compute camera right vector in a Y-up world: right = normalize(cross(front, up)).
        lua.set_function("GetCameraRight", []() -> glm::vec3
                         {
            Game& game = Game::GetInstance();
            if (!game.cam) {
                return glm::vec3(1.0f, 0.0f, 0.0f);
            }

            const glm::vec3& front = game.cam->front;
            glm::vec3 right(-front.z, 0.0f, front.x);
            float len = glm::length(right);
            if (len < 0.0001f) {
                return glm::vec3(1.0f, 0.0f, 0.0f);
            }
            return right / len; });

        // What a point of the window (as in CLICK and CURSOR events) shows of the ground at a height: its x and z,
        // or nil where there is no ground.
        lua.set_function("GetGroundPoint", [](float cursorX, float cursorY, sol::optional<float> height)
                             -> std::tuple<sol::optional<float>, sol::optional<float>>
                         {
            const Game &game = Game::GetInstance();
            if (!game.cam || !game.windowManager) {
                return {};
            }
            const auto point = PointOnGround(*game.cam, glm::vec2(cursorX, cursorY), game.windowManager->GetSize(),
                                             height.value_or(0.0f));
            if (!point) {
                return {};
            }
            return {point->x, point->z}; });

        // Compute a spawn position relative to the current camera orientation.
        // distance: along camera.front, lateral: along camera.right, vertical: along +Y, baseYOffset: applied to vertical.
        lua.set_function("ComputeCameraSpawnPosition", [](float distance, float lateral, float vertical, float baseYOffset) -> glm::vec3
                         {
            Game& game = Game::GetInstance();
            if (!game.cam) {
                return glm::vec3(0.0f, 0.0f, 0.0f);
            }

            const glm::vec3& front = game.cam->front;
            const glm::vec3 camPos = game.cam->transform.Pos;

            glm::vec3 right(-front.z, 0.0f, front.x);
            float len = glm::length(right);
            if (len < 0.0001f) {
                right = glm::vec3(1.0f, 0.0f, 0.0f);
            } else {
                right /= len;
            }

            glm::vec3 pos = camPos + front * distance + right * lateral;
            pos.y += vertical + baseYOffset;
            return pos; });

        // Move an entity along camera.front by distance units (positive = along front).
        lua.set_function("MoveEntityAlongCameraFront", [](EntityID id, float distance)
                         {
            Game& game = Game::GetInstance();
            if (!game.cam) {
                return;
            }

            Transform& t = Registry::GetInstance().GetComponent<Transform>(id);
            t.Pos += game.cam->front * distance; });

        // Project vector (entityPos - cameraPos) onto camera.front.
        lua.set_function("DistanceAlongCameraFront", [](EntityID id) -> float
                         {
            Game& game = Game::GetInstance();
            if (!game.cam) {
                return 0.0f;
            }

            Transform& t = Registry::GetInstance().GetComponent<Transform>(id);
            const glm::vec3 d = t.Pos - game.cam->transform.Pos;
            return glm::dot(d, game.cam->front); });

        // ====================================================================
        // Tiled background renderer (procedural tiles + GPU cache)
        // ====================================================================

        sol::table backgroundTiles = lua.create_table();

        backgroundTiles["Enable"] = [](bool enabled)
        { TiledBackgroundRenderer::GetInstance().SetEnabled(enabled); };

        backgroundTiles["Configure"] = [](sol::table cfg)
        {
            TiledBackgroundConfig c{};

            auto setNumber = [&](const char* key, auto setter)
            {
                sol::object v = cfg[key];
                if (!v.valid()) {
                    return;
                }
                if (v.is<double>()) {
                    setter(static_cast<float>(v.as<double>()));
                } else if (v.is<int>()) {
                    setter(static_cast<float>(v.as<int>()));
                } else if (v.is<float>()) {
                    setter(v.as<float>());
                } else if (v.is<std::string>()) {
                    try {
                        setter(std::stof(v.as<std::string>()));
                    } catch (...) {
                    }
                }
            };

            auto setInt = [&](const char* key, auto setter)
            {
                sol::object v = cfg[key];
                if (!v.valid()) {
                    return;
                }
                if (v.is<int>()) {
                    setter(v.as<int>());
                } else if (v.is<double>()) {
                    setter(static_cast<int>(v.as<double>()));
                } else if (v.is<std::string>()) {
                    try {
                        setter(std::stoi(v.as<std::string>()));
                    } catch (...) {
                    }
                }
            };

            auto setBool = [&](const char* key, auto setter)
            {
                sol::object v = cfg[key];
                if (!v.valid()) {
                    return;
                }
                if (v.is<bool>()) {
                    setter(v.as<bool>());
                } else if (v.is<int>()) {
                    setter(v.as<int>() != 0);
                } else if (v.is<std::string>()) {
                    std::string s = v.as<std::string>();
                    std::transform(s.begin(), s.end(), s.begin(),
                                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                    if (s == "true" || s == "1" || s == "yes") {
                        setter(true);
                    } else if (s == "false" || s == "0" || s == "no") {
                        setter(false);
                    }
                }
            };

            setBool("enabled", [&](bool v) { c.enabled = v; });
            setNumber("planeY", [&](float v) { c.planeY = v; });
            setNumber("farDistance", [&](float v) { c.farDistance = v; });
            setNumber("widthMultiplier", [&](float v) { c.widthMultiplier = v; });
            setInt("tileResolution", [&](int v) { c.tileResolution = v; });
            setInt("heightResolution", [&](int v) { c.heightResolution = v; });
            setInt("cacheSlots", [&](int v) { c.cacheSlots = v; });
            setInt("maxUploadsPerFrame", [&](int v) { c.maxUploadsPerFrame = v; });
            setNumber("tileWorldSize", [&](float v) { c.tileWorldSize = v; });
            setInt("lodCount", [&](int v) { c.lodCount = v; });
            setNumber("lodScale", [&](float v) { c.lodScale = v; });
            setNumber("lodSplitFactor", [&](float v) { c.lodSplitFactor = v; });

            setInt("meshResolution", [&](int v) { c.meshResolution = v; });

            setNumber("gridSpacing", [&](float v) { c.gridSpacing = v; });
            setInt("majorEvery", [&](int v) { c.majorEvery = v; });

            bool hadMinorWidth = false;
            bool hadMajorWidth = false;
            bool hadLegacyLineWidth = false;
            float legacyLineWidth = 0.0f;

            setNumber("minorLineWidth", [&](float v) { c.minorLineWidth = v; hadMinorWidth = true; });
            setNumber("majorLineWidth", [&](float v) { c.majorLineWidth = v; hadMajorWidth = true; });

            ReadColor(cfg, "minorLineColor", c.minorLineColor);
            ReadColor(cfg, "majorLineColor", c.majorLineColor);

            // Horizon termination line (magenta): thickness in pixels.
            setNumber("horizonLinePixels", [&](float v) { c.horizonLinePixels = v; });

            // Mountains (distant elevation beyond horizon).
            if (const sol::optional<std::string> source = cfg["mountainSource"])
            {
                if (const auto parsed = TerrainSourceFromName(*source))
                {
                    c.mountainSource = *parsed;
                }
                else
                {
                    LOG_WARNING("BackgroundTiles: unknown mountainSource '{}'; using 'folds'", *source);
                }
            }
            setBool("mountainOcclusion", [&](bool v) { c.mountainOcclusion = v; });
            setNumber("mountainExtraDistance", [&](float v) { c.mountainExtraDistance = v; });
            setNumber("mountainHeight", [&](float v) { c.mountainHeight = v; });
            setNumber("mountainNoiseScale", [&](float v) { c.mountainNoiseScale = v; });
            setNumber("mountainFeatureSize", [&](float v) { c.mountainFeatureSize = v; });
            setNumber("mountainDetail", [&](float v) { c.mountainDetail = v; });
            setNumber("mountainFadeDistance", [&](float v) { c.mountainFadeDistance = v; });
            setNumber("mountainRiseExponent", [&](float v) { c.mountainRiseExponent = v; });
            setNumber("skirtDepth", [&](float v) { c.skirtDepth = v; });
            setNumber("sunShadowStrength", [&](float v) { c.sunShadowStrength = v; });
            setNumber("mountainGridScale", [&](float v) { c.mountainGridScale = v; });
            setNumber("mountainMajorStrength", [&](float v) { c.mountainMajorStrength = v; });

            // Mountain composition (optional side ranges).
            setNumber("mountainSideStrength", [&](float v) { c.mountainSideStrength = v; });
            setNumber("mountainSideOffsetX", [&](float v) { c.mountainSideOffsetX = v; });
            setNumber("mountainSideWidthX", [&](float v) { c.mountainSideWidthX = v; });
            setNumber("mountainSideBase", [&](float v) { c.mountainSideBase = v; });

            // Back-compat: lineWidth previously drove both minor and major widths (major was ~1.5x).
            setNumber("lineWidth", [&](float v) { legacyLineWidth = v; hadLegacyLineWidth = true; });
            if (hadLegacyLineWidth)
            {
                if (!hadMinorWidth)
                {
                    c.minorLineWidth = legacyLineWidth;
                }
                if (!hadMajorWidth)
                {
                    c.majorLineWidth = legacyLineWidth * 1.5f;
                }
            }

            TiledBackgroundRenderer::GetInstance().Configure(c);
        };

        lua["BackgroundTiles"] = backgroundTiles;

    // ====================================================================
    // Sky background renderer (fullscreen gradient + sun)
    // ====================================================================

    {
        sol::table backgroundSky = lua.create_table();

        backgroundSky["Enable"] = [](bool enabled)
        { SkyBackgroundRenderer::GetInstance().SetEnabled(enabled); };

        backgroundSky["Configure"] = [](sol::table cfg)
        {
            SkyBackgroundConfig c{};

            auto setNumber = [&](const char *key, auto setter)
            {
                sol::object v = cfg[key];
                if (!v.valid())
                {
                    return;
                }
                if (v.is<double>())
                {
                    setter(static_cast<float>(v.as<double>()));
                }
                else if (v.is<int>())
                {
                    setter(static_cast<float>(v.as<int>()));
                }
                else if (v.is<float>())
                {
                    setter(v.as<float>());
                }
                else if (v.is<std::string>())
                {
                    try
                    {
                        setter(std::stof(v.as<std::string>()));
                    }
                    catch (...)
                    {
                    }
                }
            };

            auto setInt = [&](const char *key, auto setter)
            {
                sol::object v = cfg[key];
                if (!v.valid())
                {
                    return;
                }
                if (v.is<int>())
                {
                    setter(v.as<int>());
                }
                else if (v.is<double>())
                {
                    setter(static_cast<int>(v.as<double>()));
                }
                else if (v.is<std::string>())
                {
                    try
                    {
                        setter(std::stoi(v.as<std::string>()));
                    }
                    catch (...)
                    {
                    }
                }
            };

            auto setBool = [&](const char *key, auto setter)
            {
                sol::object v = cfg[key];
                if (!v.valid())
                {
                    return;
                }
                if (v.is<bool>())
                {
                    setter(v.as<bool>());
                }
                else if (v.is<int>())
                {
                    setter(v.as<int>() != 0);
                }
            };

            auto setVec3 = [&](const char *key, glm::vec3 &out) { ReadColor(cfg, key, out); };

            auto setVec2 = [&](const char *key, glm::vec2 &out)
            {
                sol::object v = cfg[key];
                if (!v.valid() || !v.is<sol::table>())
                {
                    return;
                }

                sol::table t = v.as<sol::table>();
                auto getF = [&](const char *k, int idx, float &dst)
                {
                    sol::object o = t[k];
                    if (!o.valid())
                    {
                        o = t[idx];
                    }
                    if (!o.valid())
                    {
                        return;
                    }
                    if (o.is<double>())
                    {
                        dst = static_cast<float>(o.as<double>());
                    }
                    else if (o.is<int>())
                    {
                        dst = static_cast<float>(o.as<int>());
                    }
                    else if (o.is<float>())
                    {
                        dst = o.as<float>();
                    }
                };

                getF("x", 1, out.x);
                getF("y", 2, out.y);
            };

            setBool("enabled", [&](bool v) { c.enabled = v; });
            setVec3("topColor", c.topColor);
            setVec3("bottomColor", c.bottomColor);
            setNumber("horizonY", [&](float v) { c.horizonY = v; });
            setNumber("horizonGlow", [&](float v) { c.horizonGlow = v; });
            setVec3("horizonColor", c.horizonColor);
            setVec2("sunPos", c.sunPos);
            setNumber("sunRadius", [&](float v) { c.sunRadius = v; });
            setNumber("sunGlow", [&](float v) { c.sunGlow = v; });
            setVec3("sunColor", c.sunColor);
            setInt("sunStripeCount", [&](int v) { c.sunStripeCount = v; });
            setNumber("sunStripeFill", [&](float v) { c.sunStripeFill = v; });
            setNumber("sunStripeTopClear", [&](float v) { c.sunStripeTopClear = v; });
            setNumber("sunHorizonMix", [&](float v) { c.sunHorizonMix = v; });

            setBool("mountainsEnabled", [&](bool v) { c.mountainsEnabled = v; });
            setBool("mountainsOccludeSun", [&](bool v) { c.mountainsOccludeSun = v; });
            setVec3("mountainColor", c.mountainColor);
            setNumber("mountainBaseY", [&](float v) { c.mountainBaseY = v; });
            setNumber("mountainHeight", [&](float v) { c.mountainHeight = v; });
            setNumber("mountainScale", [&](float v) { c.mountainScale = v; });
            setNumber("mountainDetail", [&](float v) { c.mountainDetail = v; });
            setNumber("mountainScrollSpeed", [&](float v) { c.mountainScrollSpeed = v; });
            setNumber("mountainEdgePixels", [&](float v) { c.mountainEdgePixels = v; });

            SkyBackgroundRenderer::GetInstance().Configure(c);
        };

        lua["BackgroundSky"] = backgroundSky;
    }

    // Where the sun in the sky is, for a scene whose light follows it (environment.sun.followSky).
    {
        sol::table sky = lua.create_table();

        // (0, 0) is the screen's bottom left, (1, 1) its top right.
        sky["SetOnScreen"] = [](float x, float y)
        {
            SkySun sun;
            sun.screen = glm::vec2(x, y);
            RenderSystem::SetSkySun(sun);
        };

        // From the scene to the sun, any length: 0, 1, 0 is straight up.
        sky["SetDirection"] = [](float x, float y, float z)
        {
            const glm::vec3 direction(x, y, z);
            if (!(glm::length(direction) > 1e-6f))
            {
                throw std::invalid_argument("SkySun.SetDirection needs a direction that isn't zero");
            }
            SkySun sun;
            sun.direction = direction;
            RenderSystem::SetSkySun(sun);
        };

        sky["Clear"] = []() { RenderSystem::SetSkySun(std::nullopt); };

        lua["SkySun"] = sky;
    }
    }
}

// ============================================================================
// Python Scripting
// ============================================================================

#ifdef USE_PYTHON_SCRIPTING
void ScriptManager::PreInitializePython()
{
    std::string pythonHome = PathResolver::GetBundledPythonHome();
    Config& conf = Game::GetInstance().conf;
    std::string scriptsPath = conf.ResourcePath + "scripts";
    if (!conf.GamePath.empty())
    {
        scriptsPath = conf.GamePath + "/scripts:" + scriptsPath;
    }

    // Config override takes precedence
    if (!conf.PythonHome.empty())
    {
        pythonHome = conf.PythonHome;
    }

    if (!pythonHome.empty())
    {
        // Bundled mode - set PYTHONHOME and PYTHONPATH
        setenv("PYTHONHOME", pythonHome.c_str(), 1);

        std::string pythonPath = pythonHome + "/lib/python3.13:" +
                                 pythonHome + "/lib/python3.13/site-packages:" +
                                 scriptsPath;

        // Append any additional configured paths
        if (!conf.PythonPath.empty())
        {
            pythonPath += ":" + conf.PythonPath;
        }

        setenv("PYTHONPATH", pythonPath.c_str(), 1);
        LOG_INFO("Python bundled mode: PYTHONHOME={}", pythonHome);
        LOG_DEBUG("Python bundled mode: PYTHONPATH={}", pythonPath);
    }
    else
    {
        // Development mode - just add scripts to path
        // Append any additional configured paths
        if (!conf.PythonPath.empty())
        {
            scriptsPath += ":" + conf.PythonPath;
        }

        setenv("PYTHONPATH", scriptsPath.c_str(), 1);
        LOG_INFO("Python development mode: PYTHONPATH={}", scriptsPath);
    }
}

py::object ScriptManager::ImportModule(const std::string &moduleName)
{
    // Check if the module is already imported
    py::dict sys_modules = py::module::import("sys").attr("modules").cast<py::dict>();
    if (sys_modules.contains(moduleName.c_str()))
    {
        // Module is already imported, return the existing module
        return sys_modules[moduleName.c_str()];
    }
    else
    {
        // Module is not imported yet, import and return the module
        return py::module::import(moduleName.c_str());
    }
}
#endif // USE_PYTHON_SCRIPTING

// ============================================================================
// Initialization & Shutdown - Lua and Python
// ============================================================================

void ScriptManager::Initialize()
{
    LOG_TRACE_L3("Initializing ScriptManager...");
    // Initialize Lua
    LuaBindings::RegisterEnums(lua);
    LuaBindings::RegisterTypes(lua);
    LuaBindings::RegisterFunctions(lua);
    SetDataTables(lua, {}); // None yet, but scripts can ask.
#ifdef IMHOTEP_GRIDSIM
    imhotep::gridsim::RegisterGridSim(lua);
#endif
    lua.open_libraries(sol::lib::base, sol::lib::table, sol::lib::os, sol::lib::math, sol::lib::string, sol::lib::debug, sol::lib::io);

    // Override Lua's print and provide level-aware logging helpers
    lua.set_function("print", [](sol::variadic_args args, sol::this_state s)
                     {
        sol::state_view lua(s);
        std::string source;
        int line = 0;
        GetLuaSourceLocation(lua, source, line);
        std::string output = BuildLuaArgsString(lua, args, 0);
        LOG_DEBUG("[Lua] {}:{} - {}", source, line, output); });

    lua.set_function("log", [](sol::variadic_args args, sol::this_state s)
                     {
        sol::state_view lua(s);
        std::string source;
        int line = 0;
        GetLuaSourceLocation(lua, source, line);

        if (args.size() == 0)
        {
            LOG_INFO("[Lua] {}:{} -", source, line);
            return;
        }

        std::string level = "info";
        auto it = args.begin();
        if (it != args.end())
        {
            sol::function tostring = lua["tostring"];
            sol::object levelObj = tostring(*it);
            if (levelObj.is<std::string>())
            {
                level = levelObj.as<std::string>();
            }
        }

        std::string output = BuildLuaArgsString(lua, args, 1);
        LogLuaWithLevel(level, source, line, output); });

    lua.set_function("log_trace", [](sol::variadic_args args, sol::this_state s)
                     {
        sol::state_view lua(s);
        std::string source;
        int line = 0;
        GetLuaSourceLocation(lua, source, line);
        std::string output = BuildLuaArgsString(lua, args, 0);
        LOG_TRACE_L1("[Lua] {}:{} - {}", source, line, output); });

    lua.set_function("log_debug", [](sol::variadic_args args, sol::this_state s)
                     {
        sol::state_view lua(s);
        std::string source;
        int line = 0;
        GetLuaSourceLocation(lua, source, line);
        std::string output = BuildLuaArgsString(lua, args, 0);
        LOG_DEBUG("[Lua] {}:{} - {}", source, line, output); });

    lua.set_function("log_info", [](sol::variadic_args args, sol::this_state s)
                     {
        sol::state_view lua(s);
        std::string source;
        int line = 0;
        GetLuaSourceLocation(lua, source, line);
        std::string output = BuildLuaArgsString(lua, args, 0);
        LOG_INFO("[Lua] {}:{} - {}", source, line, output); });

    lua.set_function("log_warning", [](sol::variadic_args args, sol::this_state s)
                     {
        sol::state_view lua(s);
        std::string source;
        int line = 0;
        GetLuaSourceLocation(lua, source, line);
        std::string output = BuildLuaArgsString(lua, args, 0);
        LOG_WARNING("[Lua] {}:{} - {}", source, line, output); });

    lua.set_function("log_error", [](sol::variadic_args args, sol::this_state s)
                     {
        sol::state_view lua(s);
        std::string source;
        int line = 0;
        GetLuaSourceLocation(lua, source, line);
        std::string output = BuildLuaArgsString(lua, args, 0);
        LOG_ERROR("[Lua] {}:{} - {}", source, line, output); });

    lua.set_function("log_critical", [](sol::variadic_args args, sol::this_state s)
                     {
        sol::state_view lua(s);
        std::string source;
        int line = 0;
        GetLuaSourceLocation(lua, source, line);
        std::string output = BuildLuaArgsString(lua, args, 0);
        LOG_CRITICAL("[Lua] {}:{} - {}", source, line, output); });

    CreateList(EVENT_QUEUE);

    LOG_TRACE_L1("Lua: Running init.lua");
    const std::string initScript = Game::GetInstance().conf.ResourcePath + "scripts/init.lua";
    if (!Run(initScript))
    {
        throw std::runtime_error("Could not execute Lua init script: " + initScript);
    }

#ifdef USE_PYTHON_SCRIPTING
    // Initialize Python
    PreInitializePython();
    guard = std::make_unique<py::scoped_interpreter>();
    LOG_TRACE_L1("Python: Running init.py");
    std::ifstream file(Game::GetInstance().conf.ResourcePath + "scripts/init.py");
    if (!file.is_open())
    {
        throw std::runtime_error("Could not open Python init script");
    }
    std::stringstream buffer;
    buffer << file.rdbuf();
    std::string script_content = buffer.str();
    py::exec(script_content, py::globals());
#endif

    LOG_INFO("INIT - ScriptManager: SUCCESS");
}

void ScriptManager::Shutdown()
{
    // Shutdown Lua: close the VM now, not in the static destructor at exit.
    // Closing runs __gc on every userdata still reachable from Lua (e.g.
    // RenderComponent -> Mesh), and those finalizers call into OpenGL. They
    // must run while the GL context is alive, i.e. before WindowManager
    // shuts down. Move-assigning a fresh state closes the old lua_State.
    lua["GameManager"] = sol::lua_nil;
    lua = sol::state();
    LOG_INFO("SHUTDOWN - Lua");

#ifdef USE_PYTHON_SCRIPTING
    if (!guard)
    {
        return; // Python was never started
    }

    // Shutdown Python
    try
    {
        // Clear globals
        py::dict globals = py::globals();
        std::vector<std::string> keys_to_delete;

        // Collect all keys; can't modify dict while iterating over it
        for (auto item : globals)
        {
            std::string key = py::str(item.first).cast<std::string>();
            keys_to_delete.push_back(key);
        }

        for (const auto &key : keys_to_delete)
        {
            globals.attr("pop")(key, py::none());
        }
    }
    catch (const py::error_already_set &e)
    {
        LOG_ERROR("Error clearing Python globals: {}", e.what());
    }
    guard.reset(); // End the Python interpreter

    LOG_INFO("SHUTDOWN - Python");
#endif
}
