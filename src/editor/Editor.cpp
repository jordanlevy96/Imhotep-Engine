/** @file Editor.cpp Editor window, authored-scene, and UI-template workflows. */

#include "editor/PictureSettings.h"
#include "editor/Editor.h"
#include "editor/LightSettings.h"
#include "util/ShaderMistakes.h"
#include "util/Logger.h"
#include "util/ConfigLoader.h"
#include "systems/LuaUIState.h"
#include "systems/ScriptSystem.h"
#include "systems/TweenSystem.h"
#include "systems/HierarchySystem.h"
#include "systems/RenderSystem.h"
#include "systems/SceneTransform.h"
#include "systems/SpriteSystem.h"
#include "systems/TemplateParser.h"
#include "controllers/Game.h"
#include "controllers/ScriptManager.h"
#include "util/FileIO.h"
#include "util/FrameCapture.h"
#include "perf/SystemTimings.h"

#include <sol/sol.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <set>
#include <sstream>

namespace
{
    // Insert cursor character at specified position for display
    std::string InsertCursor(const std::string &text, size_t cursorPos)
    {
        if (cursorPos > text.size())
        {
            cursorPos = text.size();
        }
        return text.substr(0, cursorPos) + "|" + text.substr(cursorPos);
    }

    /// The numbers of an object's transform that the inspector shows: `transform.<group>` in the scene file.
    struct TransformGroup
    {
        const char *group;
        const char *field; ///< Where the page has them, without the axis
        double fallback;   ///< What the scene means when it doesn't say
    };
    constexpr TransformGroup kTransformGroups[] = {
        {"pos", "data.inspector.pos", 0.0},
        {"rotation", "data.inspector.rot", 0.0},
        {"scale", "data.inspector.scale", 1.0},
    };
    constexpr float kStill = 3.0f; ///< Window units a hand may shake during a click
    constexpr const char *kAxes[] = {"x", "y", "z"};
    constexpr const char *kFieldAxes[] = {"X", "Y", "Z"};

    /// A path with the user's own folder in place of a ~ at its start, as a shell reads it.
    std::string FromHome(const std::string &path)
    {
        const char *home = std::getenv("HOME");
        return home && (path == "~" || path.rfind("~/", 0) == 0) ? home + path.substr(1) : path;
    }

    /// A number as the shortest text that reads back the same.
    std::string FormatNumber(double value)
    {
        std::string text;
        for (int digits = 6; digits <= std::numeric_limits<double>::max_digits10; ++digits)
        {
            std::ostringstream out;
            out << std::setprecision(digits) << value;
            text = out.str();
            if (std::strtod(text.c_str(), nullptr) == value)
            {
                break;
            }
        }
        return text;
    }

    bool TryParseFloatValue(const std::string &text, float &outValue)
    {
        if (text.empty())
        {
            return false;
        }

        const char *start = text.c_str();
        char *end = nullptr;
        outValue = std::strtof(start, &end);
        if (end == start)
        {
            return false;
        }

        while (*end != '\0' && std::isspace(static_cast<unsigned char>(*end)))
        {
            end++;
        }

        if (*end != '\0')
        {
            return false;
        }

        return std::isfinite(outValue);
    }
}

bool Editor::Initialize(const std::string &snapshotIpcEndpoint, const std::string &scenePath)
{
    LOG_INFO("[Editor] Starting initialization...");

    if (m_initialized)
    {
        LOG_WARNING("[Editor] Already initialized");
        return true;
    }

    // Input handlers and the authored scene controls run synchronously from Run()'s PollEvents().
    // Keep the snapshot owner on that same thread; the HTML renderer worker only rasterizes UI frames.
    {
        std::lock_guard<std::mutex> lock(m_snapshotOwnerMutex);
        m_editorThreadId = std::this_thread::get_id();
    }

    // Load config and initialize EngineCore (use editor-specific settings)
    if (!m_core.Initialize("../res/conf/editor_settings.yaml", conf, &m_camera))
    {
        return false;
    }

    // Get references to subsystems
    m_windowManager = m_core.GetWindowManager();
    m_htmlRenderer = m_core.GetHTMLRenderer();
    m_registry = m_core.GetRegistry();
    m_reactiveUI = m_core.GetReactiveUI();
    m_htmlRenderer->SetPixelRatio(m_windowManager->GetPixelRatio());

    // Initialize scene viewport (800x600 for now) with camera from EngineCore
    m_viewport = new SceneViewport();
    m_viewport->SetAntiAliasing(conf.AntiAliasing);
    Camera *camera = m_core.GetCamera();
    if (!m_viewport->Initialize(800, 600, camera))
    {
        LOG_CRITICAL("Failed to initialize SceneViewport");
        return false;
    }
    m_view.emplace(*camera);

    // Create the shell first, then project authored objects. Only scripts that ask for it run (ScriptPreview).
    LoadEditorUI();
    EffectCodePanel::Host host;
    host.getResources = [this]() { return conf.GetResources(); };
    host.state = m_reactiveUI->GetLuaState();
    host.getEffects = [this]()
    {
        std::vector<std::string> names;
        for (const auto &effect : m_sceneSession.GetEffects())
        {
            names.push_back(effect.name);
        }
        return names;
    };
    host.getError = [this](const std::string &name)
    {
        for (const auto &effect : m_sceneSession.GetEffects())
        {
            if (effect.name == name)
            {
                return GetEffectError(effect);
            }
        }
        return std::string();
    };
    host.changed = [this](const std::string &name) { OnEffectCodeChanged(name); };
    m_codePanel.Attach(std::move(host));
    if (!scenePath.empty())
    {
        m_reactiveUI->GetLuaState()->SetValue("data.scene.path", scenePath);
    }
    OpenSceneDocument(true); // A starting editor has no edits to protect.
    if (m_sceneSession.GetPath().empty())
    {
        LOG_CRITICAL("Could not open the first scene: {}", m_sceneSession.GetError());
        return false;
    }

    // Initialize UI Editor (populates templates in Lua state)
    InitializeUIEditor();

    // Force UI re-render to show templates in dropdown
    if (m_reactiveUI && m_reactiveUI->GetLuaState())
    {
        m_reactiveUI->GetLuaState()->MarkDirty();
        std::string renderedHTML = m_reactiveUI->GetRenderedHTML();
        m_htmlRenderer->UpdateHTML(renderedHTML);
    }

    // Populate scene tree with entities from Registry
    UpdateSceneTree();

    // Register keyboard input handler for editor shortcuts and text input
    m_keyboardHandlerId = m_windowManager->RegisterInputHandler([this](const InputEvent &event)
    {
        if (event.type == InputTypes::Char)
        {
            return HandleTextInput(event);
        }
        return HandleEditorInput(event);
    });

    // Register click input handler for UI interactions
    m_clickHandlerId = m_windowManager->RegisterInputHandler([this](const InputEvent &event)
    {
        if (event.type != InputTypes::Click)
        {
            return false;
        }

        // Extract click payload (platforms may use vec2 or vec3)
        try
        {
            if (std::holds_alternative<glm::vec3>(event.input))
            {
                auto click = std::get<glm::vec3>(event.input);
                return HandleUIClick(click.x, click.y, static_cast<int>(click.z));
            }
            else if (std::holds_alternative<glm::vec2>(event.input))
            {
                auto click = std::get<glm::vec2>(event.input);
                return HandleUIClick(click.x, click.y, 0); // Default to left button
            }
            else
            {
                LOG_WARNING("[Editor] Click event has unexpected payload type");
                return false;
            }
        }
        catch (const std::bad_variant_access &)
        {
            LOG_WARNING("[Editor] Failed to read click event payload");
            return false;
        }
    });

    m_scrollHandlerId = m_windowManager->RegisterInputHandler([this](const InputEvent &event)
    {
        return HandleScroll(event);
    });

    m_viewDragHandlerId = m_windowManager->RegisterInputHandler([this](const InputEvent &event)
    {
        return HandleViewDrag(event);
    });

    // Register selectEntity function for Lua event binding in ReactiveUI's state
    std::shared_ptr<LuaUIState> luaUIState = m_reactiveUI->GetLuaState();

    // Get Lua state and create methods table for ReactiveUI event dispatching
    sol::table stateTable = luaUIState->GetStateTable();

    // Get or create methods table (defensive - editor.lua should have it, but be safe)
    sol::object methodsObj = stateTable["methods"];
    sol::table methods;
    if (!methodsObj.valid() || methodsObj.get_type() == sol::type::lua_nil)
    {
        ScriptManager &scriptManager = ScriptManager::GetInstance();
        sol::state &lua = scriptManager.GetLuaState();
        methods = lua.create_table();
        stateTable["methods"] = methods;
        LOG_WARNING("[Editor] Created methods table - it should exist in editor.lua");
    }
    else
    {
        methods = methodsObj.as<sol::table>();
    }

    // Register selectEntity in the methods table - bind to C++ implementation
    methods["selectEntity"] = [this](sol::table self, uint32_t entityId)
    {
        PickEntity(static_cast<EntityID>(entityId));
    };
    methods["refreshInspector"] = [this](sol::table)
    {
        m_sceneSession.EndEditGroup();
        UpdateControls();
    };
    // Ends what was being typed, so that it can't go to another effect. Also starts a new undo step.
    const auto endTyping = [this]() { m_reactiveUI->DispatchEvent("click", "focusInput('')", {}); };
    methods["selectEffect"] = [this, endTyping](sol::table, int index)
    {
        endTyping();
        ShowEffectChoices(""); // Shows its settings instead.
        EditEffects(false, static_cast<size_t>(index));
    };
    methods["addEffect"] = [this, endTyping](sol::table, const std::string &name)
    {
        endTyping();
        const size_t place = m_sceneSession.GetEffects().size();
        ShowEffectChoices(""); // Makes room for its settings.
        EditEffects(m_sceneSession.AddEffect(conf.GetResources(), name), place);
    };
    // The presets stay open, so that they can be tried one after the other.
    methods["usePreset"] = [this, endTyping](sol::table, const std::string &id)
    {
        endTyping();
        EditEffects(m_sceneSession.UseEffectPreset(conf.GetResources(), id, true), 0);
    };
    methods["addPreset"] = [this, endTyping](sol::table, const std::string &id)
    {
        endTyping();
        const size_t place = m_sceneSession.GetEffects().size();
        EditEffects(m_sceneSession.UseEffectPreset(conf.GetResources(), id, false), place);
    };
    methods["showEffectChoices"] = [this](sol::table, const std::string &kind)
    {
        const auto open = m_reactiveUI->GetLuaState()->GetValue("data.effects.adding").as<std::string>();
        ShowEffectChoices(open == kind ? "" : kind);
    };
    methods["removeEffect"] = [this, endTyping](sol::table)
    {
        endTyping();
        if (const auto selected = GetSelectedEffect())
        {
            EditEffects(m_sceneSession.RemoveEffect(*selected), *selected);
        }
    };
    methods["moveEffect"] = [this, endTyping](sol::table, int by)
    {
        endTyping();
        if (const auto selected = GetSelectedEffect())
        {
            const int last = static_cast<int>(m_sceneSession.GetEffects().size()) - 1;
            const auto to = static_cast<size_t>(std::clamp(static_cast<int>(*selected) + by, 0, last));
            EditEffects(m_sceneSession.MoveEffect(*selected, to), to);
        }
    };
    methods["toggleEffect"] = [this, endTyping](sol::table, int index)
    {
        endTyping();
        const auto effects = m_sceneSession.GetEffects();
        if (static_cast<size_t>(index) < effects.size())
        {
            YAML::Node fields;
            fields["enabled"] = !effects[static_cast<size_t>(index)].enabled;
            // The selection stays, so one effect can be tuned while another goes on and off.
            EditEffects(m_sceneSession.SetEffect(conf.GetResources(), static_cast<size_t>(index), fields),
                        GetSelectedEffect().value_or(0));
        }
    };

    methods["showEffectsUpTo"] = [this](sol::table, int count)
    {
        auto state = m_reactiveUI->GetLuaState();
        const bool already = state->GetValue("data.effects.upTo").as<int>() == count;
        state->SetValue("data.effects.upTo", already ? -1 : count);
        UpdateEffects();
    };
    methods["toggleCode"] = [this, endTyping](sol::table)
    {
        endTyping();
        auto state = m_reactiveUI->GetLuaState();
        state->SetValue("data.code.open", !state->GetValue("data.code.open").as<bool>());
        UpdateEffects();
    };
    methods["pressCode"] = [this](sol::table, sol::table event)
    {
        if (!IsInCode())
        {
            m_reactiveUI->DispatchEvent("click", "focusInput('')", {}); // Ends what was typed elsewhere.
            m_focusedInputField = EffectCodePanel::Field;
            m_reactiveUI->GetLuaState()->SetValue("data.focusedField", m_focusedInputField);
        }
        const bool shift = m_windowManager->IsKeyPressed("LEFT_SHIFT") || m_windowManager->IsKeyPressed("RIGHT_SHIFT");
        m_codePanel.Press({event.get_or("x", 0.0f), event.get_or("y", 0.0f)}, shift);
        m_codeHeld = true;
    };
    methods["dragCode"] = [this](sol::table, sol::table event)
    {
        if (m_codeHeld)
        {
            m_codePanel.Drag({event.get_or("x", 0.0f), event.get_or("y", 0.0f)});
        }
    };
    methods["releaseCode"] = [this](sol::table) { m_codeHeld = false; };
    methods["measureCode"] = [](sol::table) {}; // Marks the letters that EffectCodePanel measures.
    methods["saveCode"] = [this](sol::table) { m_codePanel.Save(); };
    methods["discardCode"] = [this](sol::table) { m_codePanel.Discard(); };
    methods["takeCodeFile"] = [this](sol::table) { m_codePanel.TakeFile(); };
    methods["openCodeOutside"] = [this](sol::table) { m_codePanel.OpenOutside(); };
    methods["goToCodeLine"] = [this](sol::table, int line) { m_codePanel.GoTo(line); };

    methods["openScene"] = [this](sol::table) { OpenSceneDocument(); };
    methods["discardAndOpenScene"] = [this](sol::table) { OpenSceneDocument(true); };
    methods["saveScene"] = [this](sol::table) { SaveSceneDocument(); };
    methods["saveSceneAs"] = [this](sol::table) { SaveSceneDocument(true); };
    methods["undoScene"] = [this](sol::table) { StepSceneHistory(false); };
    methods["redoScene"] = [this](sol::table) { StepSceneHistory(true); };
    methods["newScene"] = [this](sol::table) { CreateSceneDocument(); };
    methods["discardAndNewScene"] = [this](sol::table) { CreateSceneDocument(true); };
    methods["addSceneObject"] = [this](sol::table) { AddSceneObject(); };
    methods["deleteObject"] = [this](sol::table) { DeleteSelectedObject(); };
    methods["editObjectName"] = [this](sol::table) { EditObjectName(); };
    methods["lookAtSelected"] = [this](sol::table) { LookAtSelected(); };
    methods["resetView"] = [this](sol::table) { ResetView(); };
    methods["togglePerspective"] = [this](sol::table) { TogglePerspective(); };
    methods["setGameCamera"] = [this](sol::table) { SetGameCamera(true); };
    methods["removeGameCamera"] = [this](sol::table) { SetGameCamera(false); };
    methods["assignSceneMesh"] = [this](sol::table) { AssignSceneComponent(false); };
    methods["assignScenePicture"] = [this](sol::table) { AssignPicture(m_reactiveUI->GetLuaState()->GetValue("data.scene.picture").as<std::string>()); };
    methods["choosePicture"] = [this](sol::table, const std::string &file) { AssignPicture(file); };
    methods["assignSceneScript"] = [this](sol::table) { AssignSceneComponent(true); };
    methods["grabControl"] = [this](sol::table, const std::string &key, sol::table event)
    {
        m_reactiveUI->DispatchEvent("click", "focusInput('')", {}); // Also starts a new undo step.
        m_heldControl = key;
        m_heldAcross = event.get_or("across", 0.0);
    };
    methods["dragControl"] = [this](sol::table, sol::table event)
    {
        if (!m_heldControl.empty())
        {
            m_heldAcross = event.get_or("across", 0.0);
        }
    };
    methods["releaseControl"] = [this](sol::table) { EndControlDrag(); };
    methods["chooseControl"] = [this](sol::table, const std::string &choice)
    {
        const size_t split = choice.find('=');
        m_sceneSession.EndEditGroup();
        SetControl(choice.substr(0, split), choice.substr(split + 1));
    };
    methods["resetControl"] = [this](sol::table, const std::string &key)
    {
        m_sceneSession.EndEditGroup();
        SetControl(key, std::nullopt);
    };
    methods["editControl"] = [this](sol::table, const std::string &key)
    {
        auto state = m_reactiveUI->GetLuaState();
        for (const auto &setting : GetShownSettings())
        {
            if (setting.control.key == key)
            {
                state->SetValue("data.controls.editing", key);
                state->SetValue("data.controls.text", setting.value);
                m_reactiveUI->DispatchEvent("click", "focusInput('data.controls.text')", {});
            }
        }
    };
    methods["addSceneModule"] = [this](sol::table) { EditSceneModules(-1, 0); };
    methods["removeSceneModule"] = [this](sol::table, int index) { EditSceneModules(index, 0); };
    methods["moveSceneModuleUp"] = [this](sol::table, int index) { EditSceneModules(index, -1); };
    methods["moveSceneModuleDown"] = [this](sol::table, int index) { EditSceneModules(index, 1); };
    methods["toggleSceneCapability"] = [this](sol::table, const std::string &name) { ToggleSceneCapability(name); };
    methods["requestQuit"] = [this](sol::table) { RequestQuit(); };
    methods["cancelQuit"] = [this](sol::table) { SetQuitDialogOpen(false); };
    methods["quitWithoutSaving"] = [this](sol::table) { m_shouldClose = true; };
    methods["saveAndQuit"] = [this](sol::table)
    {
        if (!m_codePanel.SaveAll())
        {
            m_reactiveUI->GetLuaState()->SetValue("data.scene.error", "The code of an effect can't be saved.");
            m_reactiveUI->GetLuaState()->MarkDirty();
            return;
        }
        // A new scene has no file yet, so it goes to the path the dialog shows.
        if (m_sceneSession.IsDirty())
        {
            SaveSceneDocument(m_sceneSession.GetPath().empty());
        }
        // If the save failed, the dialog stays open and shows why.
        m_shouldClose = !m_sceneSession.IsDirty();
    };
    methods["selectGameConfig"] = [this](sol::table)
    {
        SelectGameConfig();
        UpdatePlayStatus();
    };
    methods["startScenePlay"] = [this](sol::table)
    {
        if (const auto unsaved = m_codePanel.GetUnsavedInScene(); !unsaved.empty())
        {
            m_playSession.Refuse("Save the code of " + unsaved.front() + " before Play: the game reads the file.");
        }
        else if (SelectGameConfig())
        {
            m_playSession.Start(m_sceneSession.GetPath(), m_sceneSession.IsDirty(),
                                IMHOTEP_PLAY_EXECUTABLE, std::filesystem::current_path().string());
        }
        UpdatePlayStatus();
    };
    methods["stopScenePlay"] = [this](sol::table)
    {
        m_playSession.Stop();
        UpdatePlayStatus();
    };
    methods["toggleSceneStrict"] = [this](sol::table)
    {
        const auto scene = m_sceneSession.Snapshot();
        m_sceneSession.SetStrictMode(!scene["strict"].as<bool>(false));
        UpdateSceneStatus();
    };

    // Register UI Editor methods
    methods["loadTemplate"] = [this](sol::table self)
    {
        // Read template name from Lua state (v-model will have already updated it)
        auto luaState = m_reactiveUI->GetLuaState();
        if (luaState)
        {
            sol::object nameObj = luaState->GetValue("data.uiEditor.currentTemplate");
            if (nameObj.valid() && nameObj.get_type() == sol::type::string)
            {
                std::string templateName = nameObj.as<std::string>();
                if (!templateName.empty())
                {
                    LoadUITemplate(templateName);
                }
            }
        }
    };

    methods["onCodeChange"] = [this](sol::table self)
    {
        // Mark preview as needing update (debounced)
        m_previewNeedsUpdate = true;
        m_lastCodeChange = std::chrono::steady_clock::now();
    };

    methods["saveTemplate"] = [this](sol::table self)
    {
        SaveUITemplate();
    };

    methods["previewTemplate"] = [this](sol::table self)
    {
        UpdatePreview();
        m_reactiveUI->GetLuaState()->SetValue("data.uiEditor.activeTab", "preview");
    };

    methods["createTemplate"] = [this](sol::table self)
    {
        // Read template name from Lua state
        auto luaState = m_reactiveUI->GetLuaState();
        if (luaState)
        {
            sol::object nameObj = luaState->GetValue("data.uiEditor.newTemplateName");
            if (nameObj.valid() && nameObj.get_type() == sol::type::string)
            {
                std::string templateName = nameObj.as<std::string>();
                if (templateName.empty())
                {
                    luaState->SetValue("data.uiEditor.errorMessage", "Template name is empty");
                    luaState->MarkDirty();
                    return;
                }

                CreateUITemplate(templateName);
            }
        }
    };

    // Marks the element that shows the scene. HandleUIClick() and HandleViewDrag() get the mouse there first.
    methods["onViewportClick"] = [](sol::table, sol::table) {};

    methods["focusInput"] = [this](sol::table self, const std::string &fieldPath)
    {
        // Returning to a field later starts a new undo step.
        m_sceneSession.EndEditGroup();
        if (fieldPath.empty())
        {
            m_focusedInputField.clear();
            m_cursorPos = 0;
            m_selectionStart = 0;
            m_selectionEnd = 0;
            if (m_reactiveUI && m_reactiveUI->GetLuaState())
            {
                m_reactiveUI->GetLuaState()->SetValue("data.focusedField", "");
                m_reactiveUI->GetLuaState()->SetValue("data.cursorPos", 0);
            }
            return;
        }

        m_focusedInputField = fieldPath;

        // Initialize cursor at end of current value
        if (m_reactiveUI && m_reactiveUI->GetLuaState())
        {
            auto luaState = m_reactiveUI->GetLuaState();
            sol::object valueObj = luaState->GetValue(fieldPath);
            std::string value = "";
            if (valueObj.valid() && valueObj.get_type() == sol::type::string)
            {
                value = valueObj.as<std::string>();
            }
            m_cursorPos = value.size();
            m_selectionStart = m_cursorPos;
            m_selectionEnd = m_cursorPos;

            luaState->SetValue("data.focusedField", fieldPath);
            luaState->SetValue("data.cursorPos", static_cast<int>(m_cursorPos));
            luaState->SetValue("data.inspectorDisplay", InsertCursor(value, m_cursorPos));
        }
    };

    luaUIState->SetValue("methods", methods);

    m_initialized = true;
    m_shouldClose = false;
    m_timing.emplace(FrameTimingMode::SIMPLE, 60.0); // Delta only, no fixed timestep
    if (!snapshotIpcEndpoint.empty())
    {
        std::string error;
        if (!m_snapshotIpc.Start(snapshotIpcEndpoint, error))
        {
            LOG_ERROR("[Editor] Could not enable snapshot IPC: {}", error);
            Shutdown();
            return false;
        }
    }
    return true;
}

bool Editor::TryGetAuthoredSceneSnapshot(SceneSession::AuthoredSnapshot &snapshot, std::string &error) const
{
    std::lock_guard<std::mutex> lock(m_snapshotOwnerMutex);
    if (m_editorThreadId == std::thread::id{})
    {
        error = "Editor is stopped or not initialized.";
        return false;
    }
    if (std::this_thread::get_id() != m_editorThreadId)
    {
        error = "Authored scene snapshots must be requested on the Editor owner thread.";
        return false;
    }
    if (!m_initialized)
    {
        error = "Editor is stopped or not initialized.";
        return false;
    }
    auto current = m_sceneSession.GetAuthoredSnapshot();
    if (current.documentIdentity.empty())
    {
        error = "Editor has no authored scene open.";
        return false;
    }
    snapshot = std::move(current);
    error.clear();
    return true;
}

bool Editor::HandleLiveEditorRequest(const EditorSnapshotIpc::Request &request,
                                     SceneSession::AuthoredSnapshot &snapshot, std::string &error)
{
    using Kind = EditorSnapshotIpc::Request::Kind;
    SceneSession::AuthoredSnapshot current;
    if (!TryGetAuthoredSceneSnapshot(current, error))
    {
        return false;
    }
    if (request.kind == Kind::Snapshot)
    {
        snapshot = std::move(current);
        return true;
    }
    if (request.documentIdentity != current.documentIdentity)
    {
        error = "The Editor has a different scene open; inspect it again before editing.";
        return false;
    }
    if (request.expectedRevision != current.revision)
    {
        error = "Scene revision conflict: the Editor scene is at revision " + std::to_string(current.revision) +
                "; inspect it again before editing.";
        return false;
    }
    if (request.kind == Kind::SetPosition)
    {
        if (!m_sceneSession.SetPosition(request.object, request.expectedRevision, request.x, request.y, request.z))
        {
            error = m_sceneSession.GetError();
            return false;
        }
        SyncAuthoredPosition(request.object);
    }
    else if (!StepSceneHistory(request.kind == Kind::Redo))
    {
        error = m_sceneSession.GetError().empty() ? "The Editor could not step its history." : m_sceneSession.GetError();
        return false;
    }
    if (m_reactiveUI && m_reactiveUI->GetLuaState())
    {
        m_reactiveUI->GetLuaState()->MarkDirty();
    }
    return TryGetAuthoredSceneSnapshot(snapshot, error);
}

bool Editor::HandleLiveEditorReply(const EditorSnapshotIpc::Request &request, EditorSnapshotIpc::Reply &reply)
{
    using Kind = EditorSnapshotIpc::Request::Kind;
    if (request.kind == Kind::Capture)
    {
        reply.dataType = "png";
        return CaptureFramePNG(request.region == EditorSnapshotIpc::Request::Region::Viewport, reply.data,
                               reply.error);
    }
    if (request.kind == Kind::Timing)
    {
        reply.dataType = "json";
        reply.data = FrameTimingsJson();
        return true;
    }
    return HandleLiveEditorRequest(request, reply.snapshot, reply.error);
}

bool Editor::CaptureFramePNG(bool viewportOnly, std::string &png, std::string &error)
{
    if (!m_initialized || !m_windowManager || !m_windowManager->HasWindow())
    {
        error = "Editor is stopped or not initialized.";
        return false;
    }
    // Draw the current state (including edits applied this frame) into the back buffer, then read it.
    // The main loop draws and swaps its own frame afterwards, so nothing on screen changes.
    Render();
    const glm::ivec2 size = m_windowManager->GetFramebufferSize();
    const int width = size.x;
    const int height = size.y;
    std::vector<std::uint8_t> pixels;
    if (!FrameCapture::ReadBackBuffer(width, height, pixels, error))
    {
        return false;
    }
    if (!viewportOnly)
    {
        return FrameCapture::EncodePNG(width, height, pixels, png, error);
    }
    if (!m_viewportDrawn)
    {
        error = "The scene viewport is not showing; switch the Editor to the Scene view, or capture the window.";
        return false;
    }
    std::vector<std::uint8_t> viewport;
    const int x = std::clamp(m_viewportRectX, 0, width - 1);
    const int y = std::clamp(m_viewportRectY, 0, height - 1);
    const int w = std::clamp(m_viewportRectW, 1, width - x);
    const int h = std::clamp(m_viewportRectH, 1, height - y);
    return FrameCapture::CropRGB(width, height, pixels, x, y, w, h, viewport, error) &&
           FrameCapture::EncodePNG(w, h, viewport, png, error);
}

std::string Editor::FrameTimingsJson() const
{
    std::ostringstream out;
    out << std::fixed << std::setprecision(4);
    imhotep::perf::SystemTimingSummary frame;
    std::vector<imhotep::perf::SystemTimingSummary> systems;
    for (auto &summary : m_frameTimings.Summarize())
    {
        if (summary.name == "frame")
        {
            frame = std::move(summary);
        }
        else
        {
            systems.push_back(std::move(summary));
        }
    }
    out << "{\n  \"source\": \"live_editor\",\n  \"window_frames\": " << frame.samples
        << ",\n  \"window_limit\": " << FrameTimingWindow << ",\n";
    out << "  \"fps\": " << (frame.meanMs > 0.0 ? 1000.0 / frame.meanMs : 0.0) << ",\n";
    out << "  \"frame\": {";
    imhotep::perf::SystemTimings::WriteSummaryJsonFields(out, frame, "ms_per_frame");
    out << "},\n  \"systems\": [\n";
    for (size_t i = 0; i < systems.size(); ++i)
    {
        out << "    {\"name\": \"" << systems[i].name << "\", ";
        imhotep::perf::SystemTimings::WriteSummaryJsonFields(out, systems[i], "ms_per_frame");
        out << "}" << (i + 1 < systems.size() ? "," : "") << "\n";
    }
    out << "  ],\n";
    out << "  \"notes\": \"CPU wall-clock time on the Editor thread. SceneViewport and EditorUI measure GL command "
           "submission, not GPU time; SwapBuffers includes waiting for vsync. ScriptSystem does not run in the "
           "Editor.\"\n}\n";
    return out.str();
}

void Editor::ShowAuthoredTransform(EntityID entity, const std::string &name)
{
    if (entity == ENTITY_NULL || !m_registry || !m_registry->HasComponent<Transform>(entity))
    {
        return;
    }
    for (const auto &object : m_sceneSession.Snapshot()["scene"]["objects"])
    {
        if (object["name"].as<std::string>() == name)
        {
            SceneTransform::Read(object["transform"], m_registry->GetComponent<Transform>(entity));
        }
    }
}

void Editor::SyncAuthoredPosition(const std::string &name)
{
    EntityID entity = ENTITY_NULL;
    for (const auto &[id, authoredName] : m_authoredEntities)
    {
        if (authoredName == name)
        {
            entity = id;
            break;
        }
    }
    ShowAuthoredTransform(entity, name);
    if (entity != ENTITY_NULL && entity == m_selectedEntityId)
    {
        // The inspector fields would otherwise keep showing the old position.
        m_focusedInputField.clear();
        if (m_reactiveUI && m_reactiveUI->GetLuaState())
        {
            m_reactiveUI->GetLuaState()->SetValue("data.focusedField", "");
        }
        UpdateInspector();
    }
    UpdateSceneStatus();
}

void Editor::Run()
{
    if (!m_initialized)
    {
        LOG_ERROR("Cannot run editor - not initialized");
        return;
    }

    LOG_INFO("Starting editor main loop...");

    m_timing->Reset();
    m_frameTimings.SetSampleLimit(FrameTimingWindow);
    while (RunFrame())
    {
    }

    LOG_INFO("Editor main loop ended");
}

bool Editor::RunFrame()
{
    if (m_shouldClose)
    {
        return false;
    }

    // CRITICAL: Poll input events first so window is responsive
    const auto frameStart = std::chrono::steady_clock::now();
    m_windowManager->PollEvents();
    m_snapshotIpc.ProcessPendingReplies([this](const EditorSnapshotIpc::Request &request,
                                               EditorSnapshotIpc::Reply &reply)
    {
        return HandleLiveEditorReply(request, reply);
    });
    ApplyControlDrag();
    ApplyObjectDrag();
    UpdatePictureChoices();
    m_playSession.Poll();
    UpdatePlayStatus();
    if (m_windowManager->ShouldClose())
    {
        m_windowManager->CancelClose();
        RequestQuit();
    }
    if (m_shouldClose)
    {
        return false;
    }

    // Update frame timing (calculates delta)
    m_timing->Update();
    m_delta = m_timing->GetDelta();

    // Update game systems (tweens, tweens + hierarchy)
    // Note: ScriptSystem is deliberately skipped in editor mode
    UpdateSystems(m_delta);
    m_viewport->AdvanceTime(m_delta / 1000.0);
    SpriteSystem::AdvanceClock(m_delta / 1000.0);

    m_codePanel.Update();

    // Update UI Editor (handles debounced preview updates)
    {
        imhotep::perf::ScopedSystemTimer timer(&m_frameTimings, "UIEditorPreview");
        UpdateUIEditor(m_delta);
    }

    // Render editor frame (viewport + UI)
    Render();

    // Swap buffers
    {
        imhotep::perf::ScopedSystemTimer timer(&m_frameTimings, "SwapBuffers");
        m_windowManager->SwapBuffers();
    }
    m_frameTimings.Record("frame", std::chrono::duration<double, std::milli>(
                                       std::chrono::steady_clock::now() - frameStart).count());
    return true;
}

void Editor::RequestQuit()
{
    if (!HasUnsavedChanges())
    {
        LOG_INFO("[Editor] Closing");
        m_shouldClose = true;
        return;
    }
    SetQuitDialogOpen(true);
}

void Editor::SetQuitDialogOpen(bool open)
{
    auto state = m_reactiveUI->GetLuaState();
    if (open)
    {
        // Typing goes nowhere while the dialog is up.
        m_sceneSession.EndEditGroup();
        m_focusedInputField.clear();
        state->SetValue("data.focusedField", "");
        state->SetValue("data.openMenu", "");
        state->SetValue("data.scene.error", "");
        std::string code;
        for (const auto &effect : m_codePanel.GetUnsaved())
        {
            code += (code.empty() ? "" : ", ") + effect + ".shader";
        }
        state->SetValue("data.code.allUnsaved", code);
    }
    state->SetValue("data.quitDialog", open);
    state->MarkDirty();
}

bool Editor::IsQuitDialogOpen() const
{
    const auto open = m_reactiveUI->GetLuaState()->GetValue("data.quitDialog");
    return open.is<bool>() && open.as<bool>();
}

bool Editor::IsOverlayOpen() const
{
    const auto menu = m_reactiveUI->GetLuaState()->GetValue("data.openMenu");
    return IsQuitDialogOpen() || (menu.is<std::string>() && !menu.as<std::string>().empty());
}

bool Editor::RunRenderCapture(const std::string &outputPath, const std::string &selectName,
                              const std::string &inspectorTab, int frames)
{
    if (!m_initialized || !m_windowManager || !m_windowManager->HasWindow() || frames < 1)
    {
        std::cerr << "[RenderCapture] FAIL: editor is not initialized\n";
        return false;
    }

    if (!selectName.empty())
    {
        EntityID match = ENTITY_NULL;
        for (const auto &[id, name] : m_authoredEntities)
        {
            if (name == selectName)
            {
                match = id;
                break;
            }
        }
        if (match == ENTITY_NULL)
        {
            std::cerr << "[RenderCapture] FAIL: no authored object named '" << selectName << "'\n";
            return false;
        }
        SelectEntity(match);
    }
    if (!inspectorTab.empty())
    {
        m_reactiveUI->GetLuaState()->SetValue("data.code.open", inspectorTab == "code");
        CallUIMethod("showInspectorTab", inspectorTab == "code" ? "effects" : inspectorTab);
    }

    // Fixed steps and no vsync, so every run draws the same frames.
    m_windowManager->SetVSync(false);
    constexpr double fixedDelta = 1.0 / 60.0;
    for (int frame = 0; frame < frames && !m_windowManager->ShouldClose(); ++frame)
    {
        m_windowManager->PollEvents();
        UpdateSystems(fixedDelta);
        m_codePanel.Update();
        Render();
        m_windowManager->SwapBuffers();
    }

    // The UI rasterizes on its own thread; wait until it has drawn the latest state before the final frame.
    // Twice, because the code panel fills the room that it finds on the page.
    for (int pass = 0; pass < 2; ++pass)
    {
        const std::uint64_t revision = m_htmlRenderer->LoadHTMLAndGetRevision(m_reactiveUI->GetRenderedHTML());
        if (!m_htmlRenderer->WaitForHTMLRevision(revision, std::chrono::milliseconds(5000)))
        {
            std::cerr << "[RenderCapture] FAIL: UI did not finish rendering within 5 s\n";
            return false;
        }
        m_codePanel.Update();
    }
    Render();

    const glm::ivec2 size = m_windowManager->GetFramebufferSize();
    const int width = size.x;
    const int height = size.y;
    std::vector<std::uint8_t> pixels;
    std::string error;
    if (!FrameCapture::ReadBackBuffer(width, height, pixels, error) ||
        !FrameCapture::WritePPM(outputPath, width, height, pixels, error))
    {
        std::cerr << "[RenderCapture] FAIL: " << error << '\n';
        return false;
    }
    m_windowManager->SwapBuffers();
    std::cout << "[RenderCapture] wrote " << outputPath << " (" << width << "x" << height << ")\n";
    return true;
}

void Editor::Shutdown()
{
    if (!m_initialized)
    {
        return;
    }

    m_snapshotIpc.Stop();
    m_playSession.Stop();
    LOG_INFO("Shutting down editor...");

    // Unregister input handlers
    const size_t invalidId = std::numeric_limits<size_t>::max();

    if (m_keyboardHandlerId != invalidId)
    {
        m_windowManager->UnregisterInputHandler(m_keyboardHandlerId);
        m_keyboardHandlerId = invalidId;
    }
    if (m_clickHandlerId != invalidId)
    {
        m_windowManager->UnregisterInputHandler(m_clickHandlerId);
        m_clickHandlerId = invalidId;
    }
    if (m_scrollHandlerId != invalidId)
    {
        m_windowManager->UnregisterInputHandler(m_scrollHandlerId);
        m_scrollHandlerId = invalidId;
    }
    if (m_viewDragHandlerId != invalidId)
    {
        m_windowManager->UnregisterInputHandler(m_viewDragHandlerId);
        m_viewDragHandlerId = invalidId;
    }
    m_viewDrag.reset();
    m_view.reset(); // Its camera goes with the core.

    // Shutdown systems (in reverse order of initialization)
    if (m_viewport)
    {
        m_viewport->Shutdown();
        delete m_viewport;
        m_viewport = nullptr;
    }
    m_codePanel.Close();
    m_scriptPreview.Clear(); // Its scripts must go before their Lua state.
    m_core.Shutdown();

    m_initialized = false;
    LOG_INFO("Editor shutdown complete");
}

void Editor::Render()
{
    if (!m_htmlRenderer || !m_windowManager || !m_windowManager->HasWindow())
    {
        return;
    }

    // Ensure viewport matches framebuffer (handles Retina/HiDPI)
    const glm::ivec2 framebuffer = m_windowManager->GetFramebufferSize();
    const int fbWidth = framebuffer.x;
    const int fbHeight = framebuffer.y;
    glViewport(0, 0, fbWidth, fbHeight);

    // Follow the window when it moves between displays.
    const float pixelRatio = m_windowManager->GetPixelRatio();
    m_htmlRenderer->SetPixelRatio(pixelRatio);
    UpdatePanelLimit();

    // Clear screen (base background behind transparent UI)
    glClearColor(0.15f, 0.15f, 0.15f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    bool shouldRenderViewport = true;
    if (m_reactiveUI && m_reactiveUI->GetLuaState())
    {
        auto luaState = m_reactiveUI->GetLuaState();

        sol::object viewObj = luaState->GetValue("data.activeView");
        if (viewObj.valid() && viewObj.get_type() == sol::type::string)
        {
            shouldRenderViewport = (viewObj.as<std::string>() == "scene");
        }
    }

    // Use current viewport bounds from the UI layout. This keeps rendering and picking aligned.
    if (shouldRenderViewport && m_viewport)
    {
        int ixCandidate = 0, iyCandidate = 0, iwCandidate = 0, ihCandidate = 0;
        if (m_htmlRenderer->TryFindInteractiveElementBoundsByHandler("click", "onViewportClick($event)", ixCandidate, iyCandidate, iwCandidate, ihCandidate))
        {
            // Clamp to framebuffer bounds.
            ixCandidate = std::max(0, std::min(ixCandidate, fbWidth - 1));
            iyCandidate = std::max(0, std::min(iyCandidate, fbHeight - 1));
            iwCandidate = std::max(1, std::min(iwCandidate, fbWidth - ixCandidate));
            ihCandidate = std::max(1, std::min(ihCandidate, fbHeight - iyCandidate));

            m_viewportRectValid = true;
            m_viewportRectX = ixCandidate;
            m_viewportRectY = iyCandidate;
            m_viewportRectW = iwCandidate;
            m_viewportRectH = ihCandidate;
        }
    }

    m_viewportDrawn = shouldRenderViewport && m_viewport && m_viewportRectValid;
    if (m_viewportDrawn)
    {
        int ix = m_viewportRectX;
        int iy = m_viewportRectY;
        int iw = m_viewportRectW;
        int ih = m_viewportRectH;

        // Clamp cached rect to framebuffer bounds (may change during window resize).
        ix = std::max(0, std::min(ix, fbWidth - 1));
        iy = std::max(0, std::min(iy, fbHeight - 1));
        iw = std::max(1, std::min(iw, fbWidth - ix));
        ih = std::max(1, std::min(ih, fbHeight - iy));

        // Keep SceneViewport sized to the UI viewport rect (camera aspect + picking buffer).
        if (std::abs(iw - m_viewport->GetWidth()) > 1 || std::abs(ih - m_viewport->GetHeight()) > 1)
        {
            m_viewport->Resize(iw, ih);
        }

        // Convert from UI coords (top-left origin) to OpenGL framebuffer coords (bottom-left origin).
        int fbX = ix;
        int fbY = fbHeight - (iy + ih);
        m_viewport->SetPixelScale(pixelRatio);
        {
            imhotep::perf::ScopedSystemTimer timer(&m_frameTimings, "SceneViewport");
            ShowHandles();
            m_viewport->RenderToScreen(fbX, fbY, iw, ih);
        }
        if (m_viewport->GetEffects().GetErrors() != m_knownEffectErrors)
        {
            UpdateControls(); // An effect didn't compile, or does again.
        }

        // Restore full-screen viewport for UI compositing.
        glViewport(0, 0, fbWidth, fbHeight);
    }

    // Update HTML only when the Lua UI state is dirty.
    imhotep::perf::ScopedSystemTimer uiTimer(&m_frameTimings, "EditorUI");
    if (m_reactiveUI)
    {
        auto luaState = m_reactiveUI->GetLuaState();
        bool wasDirty = (luaState != nullptr) && luaState->IsDirty();
        const std::string &renderedHTML = m_reactiveUI->GetRenderedHTML();

        if (wasDirty)
        {
            m_htmlRenderer->UpdateHTML(renderedHTML);
        }
    }

    // Render editor UI
    m_htmlRenderer->Render();
}

void Editor::LoadEditorUI()
{
    // Load editor Lua state from file
    auto luaState = std::make_shared<LuaUIState>();
    if (!luaState->LoadStateFile("../res/ui/state/editor.lua"))
    {
        LOG_ERROR("Failed to load editor Lua state");
        return;
    }

#ifdef __APPLE__
    luaState->SetValue("data.commandKey", "Cmd");
#endif
    m_reactiveUI->BindLuaState(luaState);

    // Load editor HTML template from file
    std::ifstream htmlFile("../res/ui/editor.html");
    if (!htmlFile.is_open())
    {
        LOG_ERROR("Failed to open editor HTML template: ../res/ui/editor.html");
        return;
    }

    std::string editorHTML((std::istreambuf_iterator<char>(htmlFile)), std::istreambuf_iterator<char>());
    htmlFile.close();

    // Register template with ReactiveUI so directives (v-for, v-if, etc.) are processed
    m_reactiveUI->RegisterTemplateWithDirectives("EditorUI", editorHTML);

    // Get the rendered HTML and send to HTMLRenderer
    std::string renderedHTML = m_reactiveUI->GetRenderedHTML();
    m_htmlRenderer->LoadHTML(renderedHTML);
}

void Editor::UpdateSceneTree()
{
    if (!m_reactiveUI || !m_reactiveUI->GetLuaState())
    {
        LOG_WARNING("Cannot update scene tree - ReactiveUI or LuaState not available");
        return;
    }

    // Get all entities from Registry
    std::vector<EntityID> entityIds;
    for (const auto &[id, name] : m_authoredEntities)
    {
        entityIds.push_back(id);
    }
    std::sort(entityIds.begin(), entityIds.end());

    // Get Lua state directly from ScriptManager
    ScriptManager &scriptManager = ScriptManager::GetInstance();
    sol::state &lua = scriptManager.GetLuaState();

    // Get Lua UI state for SetValue
    auto luaState = m_reactiveUI->GetLuaState();

    // Create entities array as a Lua table (using Lua state directly)
    sol::table entitiesTable = lua.create_table();

    for (size_t i = 0; i < entityIds.size(); i++)
    {
        EntityID id = entityIds[i];
        std::string name = m_registry->GetEntityName(id);

        // Create entity table (using Lua state directly)
        sol::table entityTable = lua.create_table();
        entityTable["id"] = static_cast<uint32_t>(id); // Cast to Lua-safe size
        entityTable["name"] = name;

        // Get parent ID from HierarchyComponent (if exists)
        if (m_registry->HasComponent<HierarchyComponent>(id))
        {
            EntityID parent = m_registry->GetComponent<HierarchyComponent>(id).Parent;
            entityTable["parent"] = static_cast<uint32_t>(parent); // Cast to Lua-safe size
        }
        // Leave parent as nil in Lua if no HierarchyComponent

        // Add to entities array (Lua arrays are 1-indexed)
        entitiesTable[i + 1] = entityTable;
    }

    // Set entities table in state
    luaState->SetValue("data.entities", entitiesTable);
    CallUIMethod("refreshEntityList");
}

template <typename... Args> void Editor::CallUIMethod(const char *name, Args &&...args)
{
    auto state = m_reactiveUI->GetLuaState();
    sol::protected_function method = state->GetStateTable()["methods"][name];
    const auto result = method(state->GetStateTable(), std::forward<Args>(args)...);
    if (!result.valid())
    {
        const sol::error error = result;
        LOG_ERROR("[Editor] {} failed: {}", name, error.what());
    }
    state->MarkDirty();
}

void Editor::UpdatePanelLimit()
{
    constexpr float panelShare = 0.38f;
    const int limit = static_cast<int>(m_windowManager->GetSize().x * panelShare);
    auto state = m_reactiveUI->GetLuaState();
    if (limit > 0 && state && state->GetValue("data.layout.maxPanelWidth").as<int>() != limit)
    {
        state->SetValue("data.layout.maxPanelWidth", limit);
        state->MarkDirty();
    }
    constexpr float codeShare = 0.65f; // The rest is for the picture that the code makes.
    const int codeLimit = static_cast<int>(m_windowManager->GetSize().y * codeShare);
    if (codeLimit > 0 && state && state->GetValue("data.layout.maxCodeHeight").as<int>() != codeLimit)
    {
        state->SetValue("data.layout.maxCodeHeight", codeLimit);
        state->MarkDirty();
    }
}

bool Editor::HandleScroll(const InputEvent &event)
{
    if (event.type == InputTypes::Cursor)
    {
        m_cursor = std::get<glm::vec2>(event.input);
        return false; // The UI's hover handler needs it too.
    }
    if (event.type != InputTypes::Scroll || IsOverlayOpen())
    {
        return false;
    }
    if (m_codePanel.Scroll(m_cursor, std::get<glm::vec2>(event.input)))
    {
        return true;
    }
    if (ToViewport(m_cursor))
    {
        if (m_objectDrag)
        {
            return true; // The object would no longer be under the mouse.
        }
        m_view->Zoom(std::get<glm::vec2>(event.input).y, GetViewTarget());
        ShowViewMoved();
        return true;
    }
    auto state = m_reactiveUI->GetLuaState();
    const auto scroll = [&](const char *method)
    {
        // Trackpads send many small steps; whole rows come out of their sum.
        m_scrollRows -= std::get<glm::vec2>(event.input).y;
        const int rows = static_cast<int>(m_scrollRows);
        m_scrollRows -= static_cast<float>(rows);
        if (rows != 0)
        {
            CallUIMethod(method, rows);
        }
        return true;
    };
    const float inspector = std::min(state->GetValue("data.layout.inspectorWidth").as<float>(),
                                     state->GetValue("data.layout.maxPanelWidth").as<float>());
    if (state->GetValue("data.activeView").as<std::string>() == "scene" &&
        (IsEffectsTabOpen() || IsLightTabOpen() ||
         state->GetValue("data.scene.assignmentMode").as<std::string>() == "settings") &&
        m_cursor.x >= m_windowManager->GetSize().x - inspector)
    {
        return scroll("scrollControls");
    }
    const float panel = std::min(state->GetValue("data.layout.leftWidth").as<float>(),
                                 state->GetValue("data.layout.maxPanelWidth").as<float>());
    if (m_cursor.x >= panel || state->GetValue("data.activeView").as<std::string>() != "scene" ||
        state->GetValue("data.scene.sidebarTab").as<std::string>() != "scene")
    {
        return false;
    }
    return scroll("scrollEntities");
}

void Editor::UpdateSystems(double deltaTime)
{
    // Note: ScriptSystem::Update() is skipped in editor mode to avoid requiring
    // game-specific Lua EventQueue setup. Scripts should be tested in the game runtime.

    // Update animation system (tweens)
    {
        imhotep::perf::ScopedSystemTimer timer(&m_frameTimings, "TweenSystem");
        TweenSystem::Update(deltaTime);
    }

    // Update transform hierarchy (for parenting)
    {
        imhotep::perf::ScopedSystemTimer timer(&m_frameTimings, "HierarchySystem");
        HierarchySystem::Update();
    }
}

bool Editor::HandleTextInput(const InputEvent &event)
{
    if (event.type != InputTypes::Char)
    {
        return false;
    }

    // Get character from event
    if (!std::holds_alternative<std::string>(event.input))
    {
        return false;
    }

    std::string ch = std::get<std::string>(event.input);
    if (ch.empty())
    {
        return false;
    }

    if (IsInCode())
    {
        m_codePanel.Type(ch);
        return true;
    }

    // If we have a focused input field, update its value
    if (!m_focusedInputField.empty() && m_reactiveUI && m_reactiveUI->GetLuaState())
    {
        auto luaState = m_reactiveUI->GetLuaState();

        // Get current value
        sol::object currentValueObj = luaState->GetValue(m_focusedInputField);
        std::string currentValue = "";
        if (currentValueObj.valid() && currentValueObj.get_type() == sol::type::string)
        {
            currentValue = currentValueObj.as<std::string>();
        }

        // Clamp cursor position to valid range
        if (m_cursorPos > currentValue.size())
        {
            m_cursorPos = currentValue.size();
        }

        // Delete selection if there is one
        bool hasSelection = m_selectionStart != m_selectionEnd;
        if (hasSelection)
        {
            size_t selStart = std::min(m_selectionStart, m_selectionEnd);
            size_t selEnd = std::max(m_selectionStart, m_selectionEnd);
            if (selStart <= currentValue.size() && selEnd <= currentValue.size())
            {
                currentValue.erase(selStart, selEnd - selStart);
                m_cursorPos = selStart;
            }
            m_selectionStart = m_cursorPos;
            m_selectionEnd = m_cursorPos;
        }

        // Handle special characters
        if (ch == "\b" || ch == "\x7f") // Backspace
        {
            // If there was a selection, it was already deleted above
            if (!hasSelection && m_cursorPos > 0 && !currentValue.empty())
            {
                currentValue.erase(m_cursorPos - 1, 1);
                m_cursorPos--;
            }
        }
        else if (ch == "\r" || ch == "\n") // Enter - unfocus field
        {
            m_focusedInputField.clear();
            m_cursorPos = 0;
            m_selectionStart = 0;
            m_selectionEnd = 0;
            luaState->SetValue("data.focusedField", "");
            luaState->SetValue("data.cursorPos", 0);
            luaState->MarkDirty();
            return true;
        }
        else
        {
            // Insert character at cursor position
            currentValue.insert(m_cursorPos, ch);
            m_cursorPos += ch.size();
        }

        // Keep selection collapsed after edit
        m_selectionStart = m_cursorPos;
        m_selectionEnd = m_cursorPos;

        // Update value in Lua state
        luaState->SetValue(m_focusedInputField, currentValue);
        luaState->SetValue("data.cursorPos", static_cast<int>(m_cursorPos));
        luaState->SetValue("data.inspectorDisplay", InsertCursor(currentValue, m_cursorPos));
        luaState->MarkDirty(); // Trigger UI re-render

        if (m_focusedInputField.rfind("data.inspector.", 0) == 0)
        {
            ApplyInspectorEdits();
        }

        return true; // Consume event
    }

    return false; // No focused input field, pass through
}

bool Editor::HandleEditorInput(const InputEvent &event)
{
    // Only handle keyboard events
    if (event.type != InputTypes::Key)
    {
        return false; // Pass through to Lua
    }

    // Get key name from variant
    std::string key = std::get<std::string>(event.input);

    // While the quit dialog is up, it is the only thing keys reach. ESC cancels it.
    if (IsQuitDialogOpen())
    {
        if (key == "ESCAPE")
        {
            SetQuitDialogOpen(false);
        }
        return true;
    }

    // ESC - Put back a held object, close the open menu, leave the text field, or quit the editor
    if (key == "ESCAPE" && event.mods == 0)
    {
        if (m_objectDrag)
        {
            const bool moved = m_objectDrag->moved;
            EndObjectDrag();
            if (moved)
            {
                StepSceneHistory(false);
            }
            return true;
        }
        if (IsOverlayOpen())
        {
            auto state = m_reactiveUI->GetLuaState();
            state->SetValue("data.openMenu", "");
            state->MarkDirty();
            return true;
        }
        if (!m_focusedInputField.empty())
        {
            m_reactiveUI->DispatchEvent("click", "focusInput('')", {});
            return true;
        }
        RequestQuit();
        return true; // Consume event
    }

    // Quit: Ctrl/Cmd+Q. On macOS the system's own Quit gets here through ShouldClose().
    if (key == "Q" && (event.mods & (InputMods::Control | InputMods::Super)))
    {
        RequestQuit();
        return true;
    }

    if (IsInCode() && !IsOverlayOpen() && m_codePanel.Key(key, event.mods))
    {
        return true;
    }

    // Scene shortcuts use the same commands as the visible Open/Save controls.
    if (key == "S" && (event.mods & (InputMods::Control | InputMods::Super)))
    {
        SaveSceneDocument();
        return true;
    }
    if (key == "O" && (event.mods & (InputMods::Control | InputMods::Super)))
    {
        OpenSceneDocument();
        return true;
    }

    // Undo: Ctrl/Cmd+Z. Redo: Ctrl/Cmd+Shift+Z or Ctrl/Cmd+Y. Both act on the authored scene.
    const bool command = (event.mods & (InputMods::Control | InputMods::Super)) != 0;
    if (key == "Z" && command)
    {
        StepSceneHistory((event.mods & InputMods::Shift) != 0);
        return true;
    }
    if (key == "Y" && command && !(event.mods & InputMods::Shift))
    {
        StepSceneHistory(true);
        return true;
    }

    if (key == "ENTER" && !m_focusedInputField.empty())
    {
        if (!ApplyTypedText())
        {
            return true;
        }
        m_sceneSession.EndEditGroup();
        m_focusedInputField.clear();
        m_cursorPos = m_selectionStart = m_selectionEnd = 0;
        auto state = m_reactiveUI->GetLuaState();
        state->SetValue("data.focusedField", "");
        state->MarkDirty();
        return true;
    }

    // Handle text input navigation when a field is focused
    if (!m_focusedInputField.empty() && m_reactiveUI && m_reactiveUI->GetLuaState())
    {
        auto luaState = m_reactiveUI->GetLuaState();
        sol::object valueObj = luaState->GetValue(m_focusedInputField);
        std::string value = "";
        if (valueObj.valid() && valueObj.get_type() == sol::type::string)
        {
            value = valueObj.as<std::string>();
        }

        // Clamp cursor position
        if (m_cursorPos > value.size())
        {
            m_cursorPos = value.size();
        }

        bool shift = (event.mods & InputMods::Shift) != 0;
        bool ctrl = (event.mods & InputMods::Control) != 0;
#ifdef __APPLE__
        bool cmd = (event.mods & InputMods::Super) != 0;
        ctrl = ctrl || cmd; // macOS uses Cmd instead of Ctrl
#endif

        // Left arrow - move cursor left
        if (key == "LEFT")
        {
            if (m_cursorPos > 0)
            {
                m_cursorPos--;
            }
            if (!shift)
            {
                m_selectionStart = m_cursorPos;
                m_selectionEnd = m_cursorPos;
            }
            else
            {
                m_selectionEnd = m_cursorPos;
            }
            luaState->SetValue("data.cursorPos", static_cast<int>(m_cursorPos));
            luaState->SetValue("data.inspectorDisplay", InsertCursor(value, m_cursorPos));
            luaState->MarkDirty();
            return true;
        }

        // Right arrow - move cursor right
        if (key == "RIGHT")
        {
            if (m_cursorPos < value.size())
            {
                m_cursorPos++;
            }
            if (!shift)
            {
                m_selectionStart = m_cursorPos;
                m_selectionEnd = m_cursorPos;
            }
            else
            {
                m_selectionEnd = m_cursorPos;
            }
            luaState->SetValue("data.cursorPos", static_cast<int>(m_cursorPos));
            luaState->SetValue("data.inspectorDisplay", InsertCursor(value, m_cursorPos));
            luaState->MarkDirty();
            return true;
        }

        // Home - move to start
        if (key == "HOME")
        {
            m_cursorPos = 0;
            if (!shift)
            {
                m_selectionStart = 0;
                m_selectionEnd = 0;
            }
            else
            {
                m_selectionEnd = 0;
            }
            luaState->SetValue("data.cursorPos", static_cast<int>(m_cursorPos));
            luaState->SetValue("data.inspectorDisplay", InsertCursor(value, m_cursorPos));
            luaState->MarkDirty();
            return true;
        }

        // End - move to end
        if (key == "END")
        {
            m_cursorPos = value.size();
            if (!shift)
            {
                m_selectionStart = m_cursorPos;
                m_selectionEnd = m_cursorPos;
            }
            else
            {
                m_selectionEnd = m_cursorPos;
            }
            luaState->SetValue("data.cursorPos", static_cast<int>(m_cursorPos));
            luaState->SetValue("data.inspectorDisplay", InsertCursor(value, m_cursorPos));
            luaState->MarkDirty();
            return true;
        }

        // Backspace - delete character before cursor
        if (key == "BACKSPACE")
        {
            bool hasSelection = m_selectionStart != m_selectionEnd;
            if (hasSelection)
            {
                size_t selStart = std::min(m_selectionStart, m_selectionEnd);
                size_t selEnd = std::max(m_selectionStart, m_selectionEnd);
                if (selStart <= value.size() && selEnd <= value.size())
                {
                    value.erase(selStart, selEnd - selStart);
                    m_cursorPos = selStart;
                }
                m_selectionStart = m_cursorPos;
                m_selectionEnd = m_cursorPos;
            }
            else if (m_cursorPos > 0 && !value.empty())
            {
                value.erase(m_cursorPos - 1, 1);
                m_cursorPos--;
            }
            luaState->SetValue(m_focusedInputField, value);
            luaState->SetValue("data.cursorPos", static_cast<int>(m_cursorPos));
            luaState->SetValue("data.inspectorDisplay", InsertCursor(value, m_cursorPos));
            luaState->MarkDirty();
            if (m_focusedInputField.rfind("data.inspector.", 0) == 0)
            {
                ApplyInspectorEdits();
            }
            return true;
        }

        // Delete - delete character after cursor
        if (key == "DELETE")
        {
            bool hasSelection = m_selectionStart != m_selectionEnd;
            if (hasSelection)
            {
                size_t selStart = std::min(m_selectionStart, m_selectionEnd);
                size_t selEnd = std::max(m_selectionStart, m_selectionEnd);
                if (selStart <= value.size() && selEnd <= value.size())
                {
                    value.erase(selStart, selEnd - selStart);
                    m_cursorPos = selStart;
                }
                m_selectionStart = m_cursorPos;
                m_selectionEnd = m_cursorPos;
            }
            else if (m_cursorPos < value.size())
            {
                value.erase(m_cursorPos, 1);
            }
            luaState->SetValue(m_focusedInputField, value);
            luaState->SetValue("data.cursorPos", static_cast<int>(m_cursorPos));
            luaState->SetValue("data.inspectorDisplay", InsertCursor(value, m_cursorPos));
            luaState->MarkDirty();
            if (m_focusedInputField.rfind("data.inspector.", 0) == 0)
            {
                ApplyInspectorEdits();
            }
            return true;
        }

        // Ctrl+A - select all
        if (key == "A" && ctrl)
        {
            m_selectionStart = 0;
            m_selectionEnd = value.size();
            m_cursorPos = value.size();
            luaState->SetValue("data.cursorPos", static_cast<int>(m_cursorPos));
            luaState->SetValue("data.inspectorDisplay", InsertCursor(value, m_cursorPos));
            luaState->MarkDirty();
            return true;
        }

        // Ctrl+C - copy
        if (key == "C" && ctrl)
        {
            if (m_selectionStart != m_selectionEnd)
            {
                size_t selStart = std::min(m_selectionStart, m_selectionEnd);
                size_t selEnd = std::max(m_selectionStart, m_selectionEnd);
                std::string selected = value.substr(selStart, selEnd - selStart);
                m_windowManager->SetClipboardText(selected);
            }
            return true;
        }

        // Ctrl+X - cut
        if (key == "X" && ctrl)
        {
            if (m_selectionStart != m_selectionEnd)
            {
                size_t selStart = std::min(m_selectionStart, m_selectionEnd);
                size_t selEnd = std::max(m_selectionStart, m_selectionEnd);
                std::string selected = value.substr(selStart, selEnd - selStart);
                m_windowManager->SetClipboardText(selected);
                value.erase(selStart, selEnd - selStart);
                m_cursorPos = selStart;
                m_selectionStart = m_cursorPos;
                m_selectionEnd = m_cursorPos;
                luaState->SetValue(m_focusedInputField, value);
                luaState->SetValue("data.cursorPos", static_cast<int>(m_cursorPos));
                luaState->SetValue("data.inspectorDisplay", InsertCursor(value, m_cursorPos));
                luaState->MarkDirty();
                if (m_focusedInputField.rfind("data.inspector.", 0) == 0)
                {
                    ApplyInspectorEdits();
                }
            }
            return true;
        }

        // Ctrl+V - paste
        if (key == "V" && ctrl)
        {
            const std::string pasteText = m_windowManager->GetClipboardText();
            if (!pasteText.empty())
            {
                // Delete selection first if any
                if (m_selectionStart != m_selectionEnd)
                {
                    size_t selStart = std::min(m_selectionStart, m_selectionEnd);
                    size_t selEnd = std::max(m_selectionStart, m_selectionEnd);
                    value.erase(selStart, selEnd - selStart);
                    m_cursorPos = selStart;
                }
                // Insert pasted text at cursor
                value.insert(m_cursorPos, pasteText);
                m_cursorPos += pasteText.size();
                m_selectionStart = m_cursorPos;
                m_selectionEnd = m_cursorPos;
                luaState->SetValue(m_focusedInputField, value);
                luaState->SetValue("data.cursorPos", static_cast<int>(m_cursorPos));
                luaState->SetValue("data.inspectorDisplay", InsertCursor(value, m_cursorPos));
                luaState->MarkDirty();
                if (m_focusedInputField.rfind("data.inspector.", 0) == 0)
                {
                    ApplyInspectorEdits();
                }
            }
            return true;
        }
    }

    // Keys for the selected object. BACKSPACE is the delete key of a Mac.
    if (m_focusedInputField.empty() && event.mods == 0 && event.action != InputActions::Repeat && !IsOverlayOpen() &&
        IsObjectShown())
    {
        if (key == "DELETE" || key == "BACKSPACE")
        {
            DeleteSelectedObject();
            return true;
        }
        if (key == "F2")
        {
            EditObjectName();
            return true;
        }
    }

    // Keys for the scene view.
    if (m_focusedInputField.empty() && event.mods == 0 && !IsOverlayOpen() && IsSceneViewOpen())
    {
        if (key == "F")
        {
            LookAtSelected();
            return true;
        }
        if (key == "HOME")
        {
            ResetView();
            return true;
        }
    }

    // Event not handled by editor, pass to Lua
    return false;
}

void Editor::SelectEntity(EntityID entityId)
{
    LOG_INFO("[Editor] SelectEntity called with entityId={}", static_cast<uint32_t>(entityId));

    m_sceneSession.EndEditGroup();
    const auto previous = m_authoredEntities.find(m_selectedEntityId);
    if (previous != m_authoredEntities.end())
    {
        m_sceneSession.DiscardInvalidTransformDrafts(previous->second);
        UpdateSceneStatus();
    }
    m_focusedInputField.clear();
    if (m_reactiveUI && m_reactiveUI->GetLuaState())
    {
        m_reactiveUI->GetLuaState()->SetValue("data.focusedField", "");
    }

    if (entityId != ENTITY_NULL && m_authoredEntities.find(entityId) == m_authoredEntities.end())
    {
        entityId = ENTITY_NULL;
    }
    if (entityId != m_selectedEntityId)
    {
        m_objectDrag.reset();
    }
    m_selectedEntityId = entityId;

    if (m_viewport)
    {
        m_viewport->SetSelectedEntity(entityId);
        m_viewport->SetSelectedParts(m_scriptPreview.GetCreated(m_registry->GetEntityName(entityId)));
    }

    UpdateInspector();

    if (m_reactiveUI && m_reactiveUI->GetLuaState())
    {
        m_reactiveUI->GetLuaState()->MarkDirty();
    }
}

EntityID Editor::GetAuthoredEntity(EntityID entityId) const
{
    if (const std::string owner = m_scriptPreview.GetOwner(entityId); !owner.empty())
    {
        for (const auto &[id, name] : m_authoredEntities)
        {
            if (name == owner)
            {
                return id;
            }
        }
    }
    return entityId;
}

void Editor::PickEntity(EntityID entityId)
{
    entityId = GetAuthoredEntity(entityId);
    if (entityId != ENTITY_NULL)
    {
        m_reactiveUI->GetLuaState()->SetValue("data.inspectorTab", "object");
    }
    SelectEntity(entityId);
}

void Editor::UpdateInspector()
{
    if (!m_reactiveUI || !m_reactiveUI->GetLuaState())
    {
        return;
    }

    auto luaState = m_reactiveUI->GetLuaState();
    luaState->SetValue("data.scene.objectSelected", m_selectedEntityId != ENTITY_NULL);

    const auto showTransform = [&](const YAML::Node &transform)
    {
        for (const auto &[group, field, fallback] : kTransformGroups)
        {
            const auto values = transform ? transform[group] : YAML::Node();
            for (int i = 0; i < 3; ++i)
            {
                luaState->SetValue(std::string(field) + kFieldAxes[i],
                                   FormatNumber(values && values[kAxes[i]] ? values[kAxes[i]].as<double>() : fallback));
            }
        }
    };

    if (m_selectedEntityId == ENTITY_NULL)
    {
        // Clear selection
        luaState->SetValue("data.selectedEntityId", nullptr);
        luaState->SetValue("data.selectedEntityName", "");
        luaState->SetValue("data.scene.script", "");
        luaState->SetValue("data.scene.shader", "");
        luaState->SetValue("data.scene.shaderProblem", "");
        luaState->SetValue("data.scene.model", "");
        luaState->SetValue("data.scene.picture", "");
        luaState->SetValue("data.scene.luaShader", "");
        luaState->SetValue("data.scene.luaModel", "");
        showTransform(YAML::Node());
        UpdateControls();
        return;
    }

    // Get entity name
    std::string entityName = m_registry->GetEntityName(m_selectedEntityId);
    LOG_INFO("[Editor] UpdateInspector: setting selectedEntityId to {}", static_cast<uint32_t>(m_selectedEntityId));
    luaState->SetValue("data.selectedEntityId", static_cast<uint32_t>(m_selectedEntityId));
    luaState->SetValue("data.selectedEntityName", entityName);
    luaState->SetValue("data.scene.placedByScript", IsPlacedByScript(m_selectedEntityId));
    luaState->SetValue("data.scene.shaderProblem",
                       m_registry->HasComponent<RenderComponent>(m_selectedEntityId)
                           ? RenderSystem::FindShaderProblem(m_registry->GetComponent<RenderComponent>(m_selectedEntityId))
                           : std::string());

    if (m_registry->HasComponent<Transform>(m_selectedEntityId))
    {
        // Display authored values, independent of any runtime projection changes.
        const auto snapshot = m_sceneSession.Snapshot();
        for (const auto &object : snapshot["scene"]["objects"])
        {
            if (object["name"].as<std::string>() != entityName)
            {
                continue;
            }
            for (const char *field : {"script", "shader", "model", "picture", "luaShader", "luaModel"})
            {
                luaState->SetValue(std::string("data.scene.") + field, "");
            }
            if (object["components"] && object["components"].IsSequence())
            {
                for (const auto &component : object["components"])
                {
                    const auto type = component["type"].as<std::string>();
                    if (type == "LuaScript")
                    {
                        for (const auto &[property, field] : std::vector<std::pair<std::string, std::string>>{
                            {"script", "script"}, {"shader", "luaShader"}, {"model", "luaModel"}})
                        {
                            if (component[property] && component[property].IsScalar())
                            {
                                luaState->SetValue("data.scene." + field, component[property].as<std::string>());
                            }
                        }
                    }
                    else if (type == "Sprite" && component["picture"])
                    {
                        luaState->SetValue("data.scene.picture", component["picture"].as<std::string>(""));
                    }
                    else if (type == "RenderComponent" || type == "Lighting")
                    {
                        for (const char *field : {"shader", "model"})
                        {
                            if (component[field] && component[field].IsScalar())
                            {
                                luaState->SetValue(std::string("data.scene.") + field, component[field].as<std::string>());
                            }
                        }
                    }
                }
            }
            showTransform(object["transform"]);
        }
    }
    else
    {
        // No Transform component - show defaults
        showTransform(YAML::Node());
    }
    UpdateControls();
}

void Editor::ApplyInspectorEdits()
{
    const auto authored = m_authoredEntities.find(m_selectedEntityId);
    if (authored == m_authoredEntities.end() || !m_reactiveUI || !m_reactiveUI->GetLuaState())
    {
        return;
    }
    const auto edit = [&](const TransformGroup &shown, size_t axis)
    {
        const auto text = m_reactiveUI->GetLuaState()->GetValue(std::string(shown.field) + kFieldAxes[axis]);
        const std::string group = shown.group;
        const auto set = group == "scale"      ? &SceneSession::SetScaleText
                         : group == "rotation" ? &SceneSession::SetRotationText
                                               : &SceneSession::SetPositionText;
        if (text.is<std::string>() && (m_sceneSession.*set)(authored->second, axis, text.as<std::string>()))
        {
            ShowAuthoredTransform(m_selectedEntityId, authored->second);
        }
        UpdateSceneStatus();
    };
    for (const auto &shown : kTransformGroups)
    {
        for (size_t axis = 0; axis < 3; ++axis)
        {
            if (m_focusedInputField == std::string(shown.field) + kFieldAxes[axis])
            {
                edit(shown, axis);
                return;
            }
        }
    }
}

bool Editor::HandleUIClick(float x, float y, int button)
{
    LOG_INFO("[Editor] HandleUIClick called: ({}, {}) button={}", x, y, button);

    if (!m_htmlRenderer)
    {
        LOG_INFO("[Editor] HandleUIClick: no htmlRenderer");
        return false;
    }

    // Prefer direct viewport picking so selection doesn't depend on async UI hit-testing.
    if (button == MouseButtons::Left)
    {
        if (const auto at = ToViewport({x, y}))
        {
            if (m_objectDrag)
            {
                PickEntity(m_selectedEntityId); // Its handles may be over another object.
                return true;
            }
            const EntityID picked = m_viewport->PickEntityAt(at->x, at->y);
            LOG_INFO("[Editor] Viewport click at ({}, {}) picked entity {}", at->x, at->y, static_cast<uint32_t>(picked));
            if (picked == ENTITY_NULL && m_viewDrag)
            {
                m_viewDrag->onNothing = true; // The start of a drag, or else a click that selects nothing.
            }
            else
            {
                PickEntity(picked);
            }
            return true;
        }
    }

    // Pass click to HTMLRenderer for hit-testing and event dispatch.
    LOG_INFO("[Editor] HandleUIClick: passing to HandleClickEvent");
    bool result = m_htmlRenderer->HandleClickEvent(x, y, button);
    LOG_INFO("[Editor] HandleUIClick: HandleClickEvent returned {}", result);
    return result;
}

std::optional<glm::ivec2> Editor::ToViewport(const glm::vec2 &at)
{
    auto state = m_reactiveUI->GetLuaState();
    if (!m_viewport || !m_windowManager->HasWindow() || IsOverlayOpen() || !IsSceneViewOpen() ||
        state->GetValue("data.resizing.active").as<bool>())
    {
        return std::nullopt;
    }
    int x = 0, y = 0, width = 0, height = 0;
    if (!m_htmlRenderer->TryFindInteractiveElementBoundsByHandler("click", "onViewportClick($event)", x, y, width, height) ||
        width <= 0 || height <= 0)
    {
        return std::nullopt;
    }
    m_viewportRectValid = true;
    m_viewportRectX = x;
    m_viewportRectY = y;
    m_viewportRectW = width;
    m_viewportRectH = height;

    const glm::ivec2 framebuffer = m_windowManager->GetFramebufferSize();
    x = std::clamp(x, 0, framebuffer.x - 1);
    y = std::clamp(y, 0, framebuffer.y - 1);
    width = std::clamp(width, 1, framebuffer.x - x);
    height = std::clamp(height, 1, framebuffer.y - y);
    const glm::ivec2 inside = glm::ivec2(glm::floor(at * m_windowManager->GetPixelRatio())) - glm::ivec2(x, y);
    if (inside.x < 0 || inside.y < 0 || inside.x >= width || inside.y >= height)
    {
        return std::nullopt;
    }
    // Picking draws at the viewport's size, which may lag a frame behind the page's.
    if (std::abs(width - m_viewport->GetWidth()) > 1 || std::abs(height - m_viewport->GetHeight()) > 1)
    {
        m_viewport->Resize(width, height);
    }
    return glm::min(inside, glm::ivec2(m_viewport->GetWidth(), m_viewport->GetHeight()) - 1);
}

bool Editor::HandleViewDrag(const InputEvent &event)
{
    if (event.type == InputTypes::MouseButton)
    {
        const auto mouse = std::get<glm::vec4>(event.input);
        const glm::vec2 at(mouse);
        const int button = static_cast<int>(mouse.z);
        if (static_cast<int>(mouse.w) == InputActions::Release)
        {
            if (m_objectDrag && button == MouseButtons::Left)
            {
                ApplyObjectDrag();
                EndObjectDrag();
                return true;
            }
            if (!m_viewDrag || m_viewDrag->button != button)
            {
                return false;
            }
            const bool clickedNothing = m_viewDrag->onNothing && !m_viewDrag->moved;
            m_viewDrag.reset();
            if (clickedNothing)
            {
                PickEntity(ENTITY_NULL);
            }
            return true;
        }
        if (m_viewDrag || m_objectDrag || !ToViewport(at))
        {
            return false;
        }
        if (!m_focusedInputField.empty())
        {
            m_reactiveUI->DispatchEvent("click", "focusInput('')", {});
        }
        if (button == MouseButtons::Left && (event.mods & (InputMods::Shift | InputMods::Alt)) == 0 && GrabObject(at))
        {
            return true;
        }
        m_viewDrag = ViewDrag{button, button != MouseButtons::Left || (event.mods & InputMods::Shift) != 0, at, at,
                              m_view->Ahead(GetViewTarget())};
        return true;
    }
    if (event.type == InputTypes::Cursor && m_objectDrag)
    {
        const auto at = std::get<glm::vec2>(event.input);
        if (m_objectDrag->moved || glm::distance(at, m_objectDrag->start) >= kStill)
        {
            m_objectDrag->next = at;
        }
    }
    if (event.type == InputTypes::Cursor && m_viewDrag)
    {
        const auto at = std::get<glm::vec2>(event.input);
        if (!m_viewDrag->moved && glm::distance(at, m_viewDrag->start) < kStill)
        {
            return false;
        }
        const glm::vec2 moved = at - m_viewDrag->last;
        m_viewDrag->moved = true;
        m_viewDrag->last = at;
        if (m_viewDrag->slides)
        {
            m_view->Slide(moved, m_viewDrag->ahead,
                          static_cast<float>(m_viewport->GetHeight()) / m_windowManager->GetPixelRatio());
        }
        else
        {
            m_view->Turn(moved, m_viewDrag->ahead);
        }
        ShowViewMoved();
    }
    return false;
}

GizmoView Editor::GetGizmoView() const
{
    return {*m_camera, glm::vec2(m_viewport->GetWidth(), m_viewport->GetHeight()) / m_windowManager->GetPixelRatio()};
}

glm::vec2 Editor::InView(const glm::vec2 &at) const
{
    return at - glm::vec2(m_viewportRectX, m_viewportRectY) / m_windowManager->GetPixelRatio();
}

std::optional<ObjectPlace> Editor::GetSelectedPlace()
{
    const auto selected = m_authoredEntities.find(m_selectedEntityId);
    if (selected == m_authoredEntities.end() || IsPlacedByScript(m_selectedEntityId))
    {
        return std::nullopt;
    }
    const std::pair current(m_selectedEntityId, m_sceneSession.GetRevision());
    if (m_selectedPlace && m_selectedPlaceOf == current)
    {
        return m_selectedPlace;
    }
    const auto read = [&](const char *group)
    {
        const auto values = m_sceneSession.GetTransform(selected->second, group);
        return glm::dvec3(values[0], values[1], values[2]);
    };
    m_selectedPlaceOf = current;
    m_selectedPlace = ObjectPlace{read("pos"), read("rotation")};
    return m_selectedPlace;
}

bool Editor::GrabObject(const glm::vec2 &at)
{
    const auto place = GetSelectedPlace();
    if (!place)
    {
        return false;
    }
    const GizmoView view = GetGizmoView();
    std::optional<glm::vec3> held;
    auto handle = TransformGizmo(view, *place).HandleAt(InView(at));
    if (!handle)
    {
        const auto pixel = ToViewport(at);
        const EntityID picked = pixel ? m_viewport->PickEntityAt(pixel->x, pixel->y) : ENTITY_NULL;
        if (picked == ENTITY_NULL || GetAuthoredEntity(picked) != m_selectedEntityId)
        {
            return false;
        }
        handle = GizmoHandle{};
        if (picked != m_selectedEntityId)
        {
            held = m_viewport->GetEntityBall(picked).center;
        }
    }
    m_objectDrag = ObjectDrag{TransformDrag(view, *place, *handle, InView(at), held), at};
    return true;
}

void Editor::ApplyObjectDrag()
{
    if (!m_objectDrag || !m_objectDrag->next)
    {
        return;
    }
    const auto selected = m_authoredEntities.find(m_selectedEntityId);
    if (selected == m_authoredEntities.end())
    {
        m_objectDrag.reset();
        return;
    }
    const ObjectPlace place = m_objectDrag->drag.MoveTo(InView(*m_objectDrag->next));
    m_objectDrag->next.reset();
    const bool turns = m_objectDrag->drag.GetHandle().kind == GizmoHandle::Kind::Turn;
    const glm::dvec3 &values = turns ? place.degrees : place.position;
    const uint64_t before = m_sceneSession.GetRevision();
    m_sceneSession.SetTransform(selected->second, turns ? "rotation" : "pos", {values.x, values.y, values.z});
    m_objectDrag->moved = m_objectDrag->moved || m_sceneSession.GetRevision() != before;
    SyncAuthoredPosition(selected->second);
}

void Editor::EndObjectDrag()
{
    m_objectDrag.reset();
    m_sceneSession.EndEditGroup();
}

void Editor::ShowHandles()
{
    std::vector<ScreenLine> lines;
    if (const auto place = GetSelectedPlace())
    {
        const TransformGizmo gizmo(GetGizmoView(), *place);
        std::optional<GizmoHandle> lit;
        if (m_objectDrag)
        {
            lit = m_objectDrag->drag.GetHandle();
        }
        else if (!m_viewDrag && ToViewport(m_cursor))
        {
            lit = gizmo.HandleAt(InView(m_cursor));
        }
        lines = gizmo.Draw(lit);
    }
    m_viewport->SetLines(std::move(lines));
}

bool Editor::IsPlacedByScript(EntityID authored) const
{
    if (m_registry->HasComponent<RenderComponent>(authored) || m_registry->HasComponent<Sprite>(authored) ||
        !m_scriptPreview.IsShown(m_registry->GetEntityName(authored)))
    {
        return false;
    }
    const auto created = m_scriptPreview.GetCreated(m_registry->GetEntityName(authored));
    return std::none_of(created.begin(), created.end(), [&](EntityID id)
    {
        while (m_registry->HasComponent<HierarchyComponent>(id) && id != authored)
        {
            id = m_registry->GetComponent<HierarchyComponent>(id).Parent;
        }
        return id == authored;
    });
}

std::vector<EntityID> Editor::GetShownParts(EntityID authored) const
{
    std::vector<EntityID> parts = m_scriptPreview.GetCreated(m_registry->GetEntityName(authored));
    if (m_registry->HasComponent<RenderComponent>(authored) || m_registry->HasComponent<Sprite>(authored))
    {
        parts.push_back(authored);
    }
    return parts;
}

SceneViewport::Ball Editor::GetSelectedBall() const
{
    std::vector<SceneViewport::Ball> balls;
    glm::vec3 least(std::numeric_limits<float>::max());
    glm::vec3 most(-least);
    for (const EntityID id : GetShownParts(m_selectedEntityId))
    {
        balls.push_back(m_viewport->GetEntityBall(id));
        least = glm::min(least, balls.back().center);
        most = glm::max(most, balls.back().center);
    }
    if (balls.empty())
    {
        return m_viewport->GetEntityBall(m_selectedEntityId);
    }
    SceneViewport::Ball around{(least + most) / 2.0f, 0.0f};
    for (const auto &ball : balls)
    {
        around.radius = std::max(around.radius, glm::distance(around.center, ball.center) + ball.radius);
    }
    return around;
}

glm::vec3 Editor::GetViewTarget() const
{
    if (m_selectedEntityId != ENTITY_NULL)
    {
        return GetSelectedBall().center;
    }
    // Where most of what the scene shows is: the median, which a few far things such as flying shapes don't pull away.
    std::array<std::vector<float>, 3> places;
    for (const auto &[authored, name] : m_authoredEntities)
    {
        for (const EntityID id : GetShownParts(authored))
        {
            const glm::vec3 center = m_viewport->GetEntityBall(id).center;
            for (int axis = 0; axis < 3; ++axis)
            {
                places[axis].push_back(center[axis]);
            }
        }
    }
    glm::vec3 target(0.0f);
    for (int axis = 0; axis < 3 && !places[axis].empty(); ++axis)
    {
        const auto middle = places[axis].begin() + places[axis].size() / 2;
        std::nth_element(places[axis].begin(), middle, places[axis].end());
        target[axis] = *middle;
    }
    return target;
}

void Editor::LookAtSelected()
{
    if (m_selectedEntityId != ENTITY_NULL)
    {
        const auto ball = GetSelectedBall();
        m_view->LookAt(ball.center, ball.radius);
        ShowViewMoved();
    }
}

void Editor::TogglePerspective()
{
    m_view->SetPerspective(m_camera->IsOrthographic(), GetViewTarget());
    ShowViewMoved();
}

void Editor::SetGameCamera(bool on)
{
    m_sceneSession.SetCamera(on ? std::optional(m_view->GetPlace()) : std::nullopt);
    m_view->SetHome(GetSceneCamera());
    if (on)
    {
        m_view->Reset(); // The scene file has rounded numbers.
    }
    UpdateSceneStatus();
    ShowViewMoved();
}

void Editor::ResetView()
{
    m_view->Reset();
    ShowViewMoved();
}

void Editor::ShowViewMoved()
{
    auto state = m_reactiveUI->GetLuaState();
    if (state->GetValue("data.viewMoved").as<bool>() == m_view->IsHome())
    {
        state->SetValue("data.viewMoved", !m_view->IsHome());
        state->MarkDirty();
    }
}

void Editor::InitializeUIEditor()
{
    // Initialize template manager
    m_templateManager = &UITemplateManager::GetInstance();
    const std::string ui = (conf.GamePath.empty() ? "../res" : conf.GamePath) + "/ui/";
    m_templateManager->Initialize(ui + "templates/", ui + "styles/", ui + "state/");

    // Populate template list in Lua state
    auto luaState = m_reactiveUI->GetLuaState();
    if (!luaState)
    {
        LOG_ERROR("[Editor] Cannot initialize UI Editor - Lua state not available");
        return;
    }

    ScriptManager &scriptManager = ScriptManager::GetInstance();
    sol::state &lua = scriptManager.GetLuaState();

    std::vector<TemplateInfo> templates = m_templateManager->ListTemplates();
    sol::table templatesTable = lua.create_table();

    for (size_t i = 0; i < templates.size(); i++)
    {
        sol::table tplTable = lua.create_table();
        tplTable["name"] = templates[i].name;
        tplTable["hasHTML"] = templates[i].hasHTML;
        tplTable["hasCSS"] = templates[i].hasCSS;
        tplTable["hasLua"] = templates[i].hasLua;
        templatesTable[i + 1] = tplTable; // Lua arrays are 1-indexed
    }

    luaState->SetValue("data.uiEditor.templates", templatesTable);
    luaState->MarkDirty();

    if (templates.size() > 0)
    {
        LOG_INFO("[Editor] UI Editor: {} template(s) loaded", templates.size());
    }
}

void Editor::UpdateUIEditor(double deltaTime)
{
    if (!m_previewNeedsUpdate)
    {
        return;
    }

    // Check if debounce time has elapsed
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastCodeChange);

    if (elapsed.count() >= PREVIEW_DEBOUNCE_MS)
    {
        UpdatePreview();
        m_previewNeedsUpdate = false;
    }
}

void Editor::LoadUITemplate(const std::string &templateName)
{
    if (!m_templateManager)
    {
        LOG_ERROR("[Editor] Cannot load template - template manager not initialized");
        return;
    }

    std::string html, css, lua;
    if (!m_templateManager->LoadTemplate(templateName, html, css, lua))
    {
        LOG_ERROR("[Editor] Failed to load template: {}", templateName);
        auto luaState = m_reactiveUI->GetLuaState();
        if (luaState)
        {
            luaState->SetValue("data.uiEditor.errorMessage", "Failed to load template: " + templateName);
            luaState->MarkDirty();
        }
        return;
    }

    // Update Lua state with template content
    auto luaState = m_reactiveUI->GetLuaState();
    if (luaState)
    {
        luaState->SetValue("data.uiEditor.currentTemplate", templateName);
        luaState->SetValue("data.uiEditor.htmlCode", html);
        luaState->SetValue("data.uiEditor.cssCode", css);
        luaState->SetValue("data.uiEditor.luaCode", lua);
        luaState->SetValue("data.uiEditor.isDirty", false);
        luaState->SetValue("data.uiEditor.errorMessage", "");
        luaState->MarkDirty();

        // Update preview immediately
        UpdatePreview();
    }

    LOG_INFO("[Editor] Loaded template: {}", templateName);
}

void Editor::SaveUITemplate()
{
    if (!m_templateManager)
    {
        LOG_ERROR("[Editor] Cannot save template - template manager not initialized");
        return;
    }

    auto luaState = m_reactiveUI->GetLuaState();
    if (!luaState)
    {
        LOG_ERROR("[Editor] Cannot save template - Lua state not available");
        return;
    }

    // Get current template name
    sol::object currentTemplateObj = luaState->GetValue("data.uiEditor.currentTemplate");
    if (!currentTemplateObj.valid() || currentTemplateObj.get_type() != sol::type::string)
    {
        LOG_ERROR("[Editor] Cannot save - no template selected");
        luaState->SetValue("data.uiEditor.errorMessage", "No template selected");
        luaState->MarkDirty();
        return;
    }

    std::string templateName = currentTemplateObj.as<std::string>();
    if (templateName.empty())
    {
        LOG_ERROR("[Editor] Cannot save - template name is empty");
        luaState->SetValue("data.uiEditor.errorMessage", "Template name is empty");
        luaState->MarkDirty();
        return;
    }

    // Get code content from Lua state
    sol::object htmlObj = luaState->GetValue("data.uiEditor.htmlCode");
    sol::object cssObj = luaState->GetValue("data.uiEditor.cssCode");
    sol::object luaObj = luaState->GetValue("data.uiEditor.luaCode");

    std::string html = htmlObj.valid() && htmlObj.get_type() == sol::type::string ? htmlObj.as<std::string>() : "";
    std::string css = cssObj.valid() && cssObj.get_type() == sol::type::string ? cssObj.as<std::string>() : "";
    std::string lua = luaObj.valid() && luaObj.get_type() == sol::type::string ? luaObj.as<std::string>() : "";

    // Save template
    if (m_templateManager->SaveTemplate(templateName, html, css, lua))
    {
        LOG_INFO("[Editor] Saved template: {}", templateName);
        luaState->SetValue("data.uiEditor.isDirty", false);
        luaState->SetValue("data.uiEditor.errorMessage", "");
    }
    else
    {
        LOG_ERROR("[Editor] Failed to save template: {}", templateName);
        luaState->SetValue("data.uiEditor.errorMessage", "Failed to save template");
    }

    luaState->MarkDirty();
}

void Editor::CreateUITemplate(const std::string &templateName)
{
    if (!m_templateManager)
    {
        LOG_ERROR("[Editor] Cannot create template - template manager not initialized");
        return;
    }

    if (templateName.empty())
    {
        auto luaState = m_reactiveUI ? m_reactiveUI->GetLuaState() : nullptr;
        if (luaState)
        {
            luaState->SetValue("data.uiEditor.errorMessage", "Template name is empty");
            luaState->MarkDirty();
        }
        return;
    }

    if (m_templateManager->TemplateExists(templateName))
    {
        LOG_WARNING("[Editor] Template already exists: {}", templateName);
        auto luaState = m_reactiveUI->GetLuaState();
        if (luaState)
        {
            luaState->SetValue("data.uiEditor.errorMessage", "Template already exists: " + templateName);
            luaState->MarkDirty();
        }
        return;
    }

    if (m_templateManager->CreateTemplate(templateName))
    {
        LOG_INFO("[Editor] Created template: {}", templateName);

        // Reload template list
        InitializeUIEditor();

        // Load the newly created template
        LoadUITemplate(templateName);
    }
    else
    {
        LOG_ERROR("[Editor] Failed to create template: {}", templateName);
        auto luaState = m_reactiveUI->GetLuaState();
        if (luaState)
        {
            luaState->SetValue("data.uiEditor.errorMessage", "Failed to create template");
            luaState->MarkDirty();
        }
    }
}

void Editor::UpdatePreview()
{
    if (!m_reactiveUI)
    {
        return;
    }

    auto luaState = m_reactiveUI->GetLuaState();
    if (!luaState)
    {
        return;
    }

    // Get code content from Lua state
    sol::object htmlObj = luaState->GetValue("data.uiEditor.htmlCode");
    sol::object cssObj = luaState->GetValue("data.uiEditor.cssCode");
    sol::object luaObj = luaState->GetValue("data.uiEditor.luaCode");

    std::string html = htmlObj.valid() && htmlObj.get_type() == sol::type::string ? htmlObj.as<std::string>() : "";
    std::string css = cssObj.valid() && cssObj.get_type() == sol::type::string ? cssObj.as<std::string>() : "";
    std::string lua = luaObj.valid() && luaObj.get_type() == sol::type::string ? luaObj.as<std::string>() : "";

    if (html.empty())
    {
        luaState->SetValue("data.uiEditor.previewHTML", "<p>No HTML content to preview</p>");
        luaState->SetValue("data.uiEditor.errorMessage", "");
        luaState->MarkDirty();
        return;
    }

    try
    {
        // Inject CSS into HTML
        std::string htmlWithCSS = html;
        size_t stylePos = htmlWithCSS.find("</head>");
        if (stylePos != std::string::npos)
        {
            std::string styleTag = "    <style>\n" + css + "    </style>\n";
            htmlWithCSS.insert(stylePos, styleTag);
        }
        else
        {
            // No </head> tag, prepend with style
            htmlWithCSS = "<style>\n" + css + "</style>\n" + htmlWithCSS;
        }

        // Try to process template directives if Lua code is provided
        std::string processedHTML = htmlWithCSS;

        if (!lua.empty())
        {
            try
            {
                ScriptManager &scriptManager = ScriptManager::GetInstance();
                sol::state &luaVM = scriptManager.GetLuaState();

                // Execute Lua code to get state table
                sol::load_result loadResult = luaVM.load(lua);
                if (loadResult.valid())
                {
                    sol::protected_function_result result = loadResult();
                    if (result.valid() && result.return_count() > 0 && result[0].is<sol::table>())
                    {
                        // TODO: Add SetStateTable to LuaUIState to avoid temp file workaround
                        std::string tempLuaFile = "../res/ui/state/.preview_temp.lua";
                        FileIO::WriteTextFile(tempLuaFile, lua);

                        TemplateParser parser;
                        parser.Parse(htmlWithCSS);

                        auto previewLuaState = std::make_shared<LuaUIState>();
                        if (previewLuaState->LoadStateFile(tempLuaFile))
                        {
                            processedHTML = parser.Evaluate(*previewLuaState);
                        }

                        std::filesystem::remove(tempLuaFile);
                    }
                }
            }
            catch (const std::exception &e)
            {
                LOG_WARNING("[Editor] Failed to process template directives in preview: {}", e.what());
                // Fall through to show HTML+CSS without directive processing
            }
        }

        // The preview numbers its event ids from zero like this page does. Rename them, or clicks on
        // the preview would run the editor's own handlers.
        const std::string eventId = "data-event-id=";
        for (size_t at = 0; (at = processedHTML.find(eventId, at)) != std::string::npos;)
        {
            processedHTML.replace(at, eventId.size(), "data-preview-id=");
        }

        // Update preview HTML
        luaState->SetValue("data.uiEditor.previewHTML", processedHTML);
        luaState->SetValue("data.uiEditor.errorMessage", "");
        luaState->MarkDirty();
    }
    catch (const std::exception &e)
    {
        LOG_ERROR("[Editor] Exception while updating preview: {}", e.what());
        luaState->SetValue("data.uiEditor.errorMessage", "Preview error: " + std::string(e.what()));
        luaState->SetValue("data.uiEditor.previewHTML", "<p style='color: #f48771;'>Error: " + std::string(e.what()) + "</p>");
        luaState->MarkDirty();
    }
}

void Editor::UpdateSceneStatus()
{
    if (m_reactiveUI && m_reactiveUI->GetLuaState())
    {
        auto state = m_reactiveUI->GetLuaState();
        state->SetValue("data.scene.currentPath", m_sceneSession.GetPath());
        state->SetValue("data.scene.dirty", m_sceneSession.IsDirty());
        state->SetValue("data.scene.canUndo", m_sceneSession.CanUndo());
        state->SetValue("data.scene.canRedo", m_sceneSession.CanRedo());
        state->SetValue("data.scene.error", m_sceneSession.GetError());
        const auto scene = m_sceneSession.Snapshot();
        sol::state &lua = ScriptManager::GetInstance().GetLuaState();
        auto modules = lua.create_table();
        if (scene["scripts"])
        {
            for (size_t i = 0; i < scene["scripts"].size(); ++i)
            {
                auto module = lua.create_table();
                module["index"] = static_cast<int>(i);
                module["path"] = scene["scripts"][i].as<std::string>();
                modules[i + 1] = module;
            }
        }
        state->SetValue("data.scene.modules", modules);
        CallUIMethod("refreshModulePage");
        const auto capabilities = scene["capabilities"];
        state->SetValue("data.scene.uiCapability", capabilities && capabilities["ui"] ? capabilities["ui"].as<bool>() : false);
        state->SetValue("data.scene.inputCapability", capabilities && capabilities["input"] ? capabilities["input"].as<bool>() : false);
        state->SetValue("data.scene.hasCamera", static_cast<bool>(scene["camera"]));
        state->SetValue("data.scene.strict", scene["strict"].as<bool>(false));
        state->MarkDirty();
    }
}

bool Editor::ApplySceneOperation(const std::function<bool(const SceneSession::PreparePreview &)> &operation,
                                 const std::string &selectedName)
{
    std::unordered_map<EntityID, std::string> staged;
    SceneEnvironment environment;
    auto discardPreview = [&]()
    {
        for (const auto &[id, name] : staged)
        {
            m_registry->DestroyEntity(id);
        }
        staged.clear();
    };
    bool opened = operation([&](const YAML::Node &scene, std::string &error)
        {
            try
            {
                environment = SceneEnvironment::FromScene(scene);
                std::unordered_map<std::string, EntityID> names;
                for (const auto &object : scene["scene"]["objects"])
                {
                    const auto name = object["name"].as<std::string>();
                    const auto id = m_registry->RegisterEntity(name);
                    staged[id] = name;
                    names[name] = id;
                    SceneTransform::Read(object["transform"], m_registry->GetComponent<Transform>(id));
                }
                for (const auto &object : scene["scene"]["objects"])
                {
                    const auto id = names.at(object["name"].as<std::string>());
                    if (!object["components"])
                    {
                        continue;
                    }
                    if (!object["components"].IsSequence())
                    {
                        throw std::runtime_error("Object components must be a sequence");
                    }
                    for (const auto &component : object["components"])
                    {
                        const auto type = component["type"].as<std::string>();
                        if (type == "Sprite")
                        {
                            Sprite sprite = SpriteSystem::Create(conf.GetResources(), SpriteSettings::Read(component));
                            m_registry->RegisterComponent<Sprite>(id, sprite);
                            continue;
                        }
                        if (type != "RenderComponent" && type != "Lighting")
                            continue; // Script and unknown components remain authored data only.
                        const std::string shader = conf.GetResources().Find("shaders/" + component["shader"].as<std::string>());
                        const std::string model = conf.GetResources().Find("models/" + component["model"].as<std::string>());
                        if (!std::filesystem::is_regular_file(shader) || !std::filesystem::is_regular_file(model))
                        {
                            throw std::runtime_error("Scene references a missing shader or model");
                        }
                        RenderComponent render(shader, model);
                        m_registry->RegisterComponent<RenderComponent>(id, render);
                        if (type == "Lighting")
                        {
                            const auto light = names.find(component["light"].as<std::string>());
                            if (light == names.end())
                            {
                                throw std::runtime_error("Scene references an unknown light object");
                            }
                            Lighting lighting(light->second);
                            m_registry->RegisterComponent<Lighting>(id, lighting);
                        }
                    }
                }
                return true;
            }
            catch (const std::exception &exception)
            {
                error = exception.what();
                discardPreview();
                return false;
            }
        });
    if (opened)
    {
        RenderSystem::SetEnvironment(environment);
        for (const auto &[id, name] : m_authoredEntities)
        {
            m_registry->DestroyEntity(id);
        }
        m_authoredEntities = std::move(staged);
        ShowScripts();
        EntityID selected = ENTITY_NULL;
        for (const auto &[id, name] : m_authoredEntities)
        {
            if (name == selectedName)
            {
                selected = id;
                break;
            }
        }
        SelectEntity(selected);
        m_cursorPos = m_selectionStart = m_selectionEnd = 0;
        UpdateSceneTree();
    }
    UpdateSceneStatus();
    return opened;
}

bool Editor::StepSceneHistory(bool redo)
{
    if (!m_reactiveUI || !m_reactiveUI->GetLuaState())
    {
        return false;
    }
    // Keep the same object selected when it still exists after the step.
    const auto selected = m_authoredEntities.find(m_selectedEntityId);
    const std::string selectedName = selected != m_authoredEntities.end() ? selected->second : std::string();
    std::set<std::string> before;
    for (const auto &[id, name] : m_authoredEntities)
    {
        before.insert(name);
    }
    const bool stepped = ApplySceneOperation([&](const SceneSession::PreparePreview &prepare)
    {
        return redo ? m_sceneSession.Redo(prepare) : m_sceneSession.Undo(prepare);
    }, selectedName);
    if (stepped)
    {
        m_view->SetHome(GetSceneCamera()); // The step may have changed it.
        ShowViewMoved();
    }
    if (stepped && m_selectedEntityId == ENTITY_NULL)
    {
        // The step brought back a deleted object, or an older name of the selected one.
        std::vector<EntityID> appeared;
        for (const auto &[id, name] : m_authoredEntities)
        {
            if (before.count(name) == 0)
            {
                appeared.push_back(id);
            }
        }
        if (appeared.size() == 1)
        {
            SelectEntity(appeared.front());
        }
    }
    if (stepped && !m_focusedInputField.empty())
    {
        // The focused field's text no longer matches the restored scene.
        m_focusedInputField.clear();
        auto state = m_reactiveUI->GetLuaState();
        state->SetValue("data.focusedField", "");
        state->MarkDirty();
    }
    return stepped;
}

void Editor::OpenSceneDocument(bool discardEdits)
{
    if (!m_reactiveUI || !m_reactiveUI->GetLuaState())
    {
        return;
    }
    const auto requested = m_reactiveUI->GetLuaState()->GetValue("data.scene.path");
    if (requested.is<std::string>())
    {
        auto state = m_reactiveUI->GetLuaState();
        std::string path = FromHome(requested.as<std::string>());
        const std::string game = ResourceFolders::GameAround(path, conf.ResourcePath);
        Config start;
        if (ResourceFolders::IsGame(path) && ConfigLoader::LoadConfig(ResourceFolders(path).Find(ResourceFolders::GameConfig), start))
        {
            path = ResourceFolders(game, conf.ResourcePath).Find(start.ScenePath); // The scene the game starts with.
        }
        const std::string before = conf.GamePath;
        SetGamePath(game); // Before opening, because the scene view needs the game's files.
        const bool opened = ApplySceneOperation([&](const SceneSession::PreparePreview &prepare)
        {
            if (!m_sceneSession.Open(path, discardEdits, prepare))
            {
                return false;
            }
            m_scriptPreview.Clear(); // Opening reads the scripts' and effects' files again too.
            m_effectSettings.Clear();
            m_viewport->GetEffects().Reload();
            PlaceCamera();
            return true;
        });
        if (!opened)
        {
            SetGamePath(before);
            return;
        }
        state->SetValue("data.scene.path", path);
        ShowGame(before);
    }
}

void Editor::SetGamePath(const std::string &folder)
{
    conf.GamePath = folder;
    Game::GetInstance().conf.GamePath = folder; // What scripts ask for files.
}

void Editor::ShowGame(const std::string &before)
{
    if (conf.GamePath == before)
    {
        return;
    }
    auto state = m_reactiveUI->GetLuaState();
    if (before.empty())
    {
        m_engineGameConfig = state->GetValue("data.play.configPath").as<std::string>();
    }
    state->SetValue("data.play.gamePath", conf.GamePath);
    state->SetValue("data.play.configPath", conf.GamePath.empty() ? m_engineGameConfig : ResourceFolders::GameConfig);
    for (const char *field : {"currentTemplate", "htmlCode", "cssCode", "luaCode"})
    {
        state->SetValue(std::string("data.uiEditor.") + field, std::string());
    }
    state->SetValue("data.uiEditor.isDirty", false);
    InitializeUIEditor(); // The game has its own templates.
}

void Editor::CreateSceneDocument(bool discardEdits)
{
    auto state = m_reactiveUI->GetLuaState();
    const auto name = state->GetValue("data.scene.name");
    if (name.is<std::string>() && ApplySceneOperation([&](const SceneSession::PreparePreview &prepare)
        {
            return m_sceneSession.Create(name.as<std::string>(), discardEdits, prepare);
        }))
    {
        PlaceCamera();
        state->SetValue("data.scene.path", (conf.GamePath.empty() ? "../res" : conf.GamePath) + "/scenes/" + name.as<std::string>() + ".yaml");
        state->MarkDirty();
    }
}

void Editor::AddSceneObject()
{
    const auto name = m_reactiveUI->GetLuaState()->GetValue("data.scene.objectName");
    if (name.is<std::string>())
    {
        ApplySceneOperation([&](const SceneSession::PreparePreview &prepare)
        {
            return m_sceneSession.AddObject(name.as<std::string>(), prepare);
        }, name.as<std::string>());
    }
}

void Editor::DeleteSelectedObject()
{
    const auto selected = m_authoredEntities.find(m_selectedEntityId);
    if (selected == m_authoredEntities.end())
    {
        return;
    }
    const std::string name = selected->second;
    m_sceneSession.DiscardInvalidTransformDrafts(name);
    ApplySceneOperation([&](const SceneSession::PreparePreview &prepare)
    {
        return m_sceneSession.RemoveObject(name, prepare);
    });
}

void Editor::EditObjectName()
{
    const auto selected = m_authoredEntities.find(m_selectedEntityId);
    if (selected != m_authoredEntities.end())
    {
        auto state = m_reactiveUI->GetLuaState();
        state->SetValue("data.inspectorTab", "object");
        state->SetValue("data.scene.error", ""); // An older one would look like the new name's.
        state->SetValue("data.objectName", selected->second);
        m_reactiveUI->DispatchEvent("click", "focusInput('data.objectName')", {});
    }
}

bool Editor::ApplyObjectName()
{
    const auto selected = m_authoredEntities.find(m_selectedEntityId);
    if (selected == m_authoredEntities.end())
    {
        return true;
    }
    const std::string name = selected->second;
    const auto typed = m_reactiveUI->GetLuaState()->GetValue("data.objectName").as<std::string>();
    return name == typed || ApplySceneOperation([&](const SceneSession::PreparePreview &prepare)
    {
        return m_sceneSession.RenameObject(name, typed, prepare);
    }, typed);
}

void Editor::AssignSceneComponent(bool luaScript)
{
    auto state = m_reactiveUI->GetLuaState();
    const auto selected = m_authoredEntities.find(m_selectedEntityId);
    if (selected == m_authoredEntities.end())
    {
        state->SetValue("data.scene.error", "Select an authored object first.");
        state->MarkDirty();
        return;
    }
    const std::string name = selected->second;
    auto text = [&](const char *field)
    {
        const auto value = state->GetValue(field);
        return value.is<std::string>() ? value.as<std::string>() : std::string();
    };
    const auto shader = text(luaScript ? "data.scene.luaShader" : "data.scene.shader");
    const auto model = text(luaScript ? "data.scene.luaModel" : "data.scene.model");
    const auto script = text("data.scene.script");
    ApplySceneOperation([&](const SceneSession::PreparePreview &prepare)
    {
        return luaScript ? m_sceneSession.AssignLuaScript(name, conf.GetResources(), script, shader, model, prepare)
                         : m_sceneSession.AssignRenderComponent(name, conf.GetResources(), shader, model, prepare);
    }, name);
}

void Editor::AssignPicture(const std::string &file)
{
    const auto selected = m_authoredEntities.find(m_selectedEntityId);
    if (selected == m_authoredEntities.end())
    {
        return;
    }
    const std::string name = selected->second;
    YAML::Node fields;
    fields["picture"] = file;
    if (const auto before = m_sceneSession.GetComponent(name, "Sprite"); before && before["picture"].as<std::string>("") != file)
    {
        for (const char *cut : {"columns", "rows", "frame", "frames"})
        {
            fields[cut] = YAML::Node(YAML::NodeType::Null); // They belong to the other file.
        }
    }
    if (ApplySceneOperation([&](const SceneSession::PreparePreview &prepare)
        {
            return m_sceneSession.SetComponent(name, conf.GetResources(), "Sprite", fields, prepare);
        }, name))
    {
        CallUIMethod("setAssignmentMode", "settings");
    }
    m_reactiveUI->GetLuaState()->MarkDirty();
}

void Editor::UpdatePictureChoices()
{
    auto state = m_reactiveUI->GetLuaState();
    std::optional<std::string> filter;
    if (IsObjectShown() && state->GetValue("data.scene.assignmentMode").as<std::string>() == "picture")
    {
        filter = m_focusedInputField == "data.scene.picture" ? state->GetValue("data.scene.picture").as<std::string>() : "";
    }
    if (filter == m_pictureFilter)
    {
        return;
    }
    m_pictureFilter = filter;
    constexpr size_t most = 12; ///< What fits below the field
    sol::table choices = ScriptManager::GetInstance().GetLuaState().create_table();
    size_t found = 0;
    for (const auto &file : filter ? PictureSettings::ListFiles(conf.GetResources()) : std::vector<std::string>())
    {
        if (file.find(*filter) != std::string::npos && ++found <= most)
        {
            choices.add(file);
        }
    }
    state->SetValue("data.pictures.files", choices);
    state->SetValue("data.pictures.more", static_cast<int>(found - std::min(found, most)));
    state->MarkDirty();
}

void Editor::SaveSceneDocument(bool saveAs)
{
    auto state = m_reactiveUI->GetLuaState();
    if (m_focusedInputField == "data.controls.text" || m_focusedInputField == "data.objectName")
    {
        if (!ApplyTypedText())
        {
            return; // What is being typed isn't valid; its error shows.
        }
        m_reactiveUI->DispatchEvent("click", "focusInput('')", {});
    }
    if (saveAs)
    {
        const auto requested = m_reactiveUI->GetLuaState()->GetValue("data.scene.path");
        if (!requested.is<std::string>() || requested.as<std::string>().empty())
        {
            state->SetValue("data.scene.error", "Enter a destination path for Save As.");
            state->MarkDirty();
            return;
        }
        const std::string path = FromHome(requested.as<std::string>());
        if (m_sceneSession.Save(path))
        {
            // The scene now belongs to the game whose folder it is in. A copy that is in no game's folder still needs
            // the files of the one it came from.
            const std::string before = conf.GamePath;
            const std::string game = ResourceFolders::GameAround(path, conf.ResourcePath);
            if (!game.empty() || !ResourceFolders(conf.ResourcePath).NameOf(path).empty())
            {
                SetGamePath(game);
                ShowGame(before);
                if (conf.GamePath != before)
                {
                    OnEffectCodeChanged(""); // The game can have its own version of an effect.
                }
            }
        }
    }
    else
    {
        m_sceneSession.Save();
    }
    UpdateSceneStatus();
}

void Editor::EditSceneModules(int index, int direction)
{
    const auto scene = m_sceneSession.Snapshot();
    std::vector<std::string> modules;
    if (scene["scripts"])
    {
        modules = scene["scripts"].as<std::vector<std::string>>();
    }
    if (index < 0)
    {
        const auto path = m_reactiveUI->GetLuaState()->GetValue("data.scene.modulePath");
        if (!path.is<std::string>())
        {
            return;
        }
        modules.push_back(path.as<std::string>());
    }
    else if (static_cast<size_t>(index) < modules.size())
    {
        if (direction == 0)
        {
            modules.erase(modules.begin() + index);
        }
        else if ((direction == -1 || direction == 1) && index + direction >= 0 &&
                 static_cast<size_t>(index + direction) < modules.size())
        {
            std::swap(modules[index], modules[index + direction]);
        }
    }
    if (m_sceneSession.SetModules(conf.GetResources(), modules))
    {
        ShowScripts();
    }
    UpdateSceneStatus();
}

void Editor::ToggleSceneCapability(const std::string &name)
{
    const auto scene = m_sceneSession.Snapshot();
    const auto capabilities = scene["capabilities"];
    const bool current = capabilities && capabilities[name] ? capabilities[name].as<bool>() : false;
    m_sceneSession.SetCapability(name, !current);
    UpdateSceneStatus();
}

bool Editor::SelectGameConfig()
{
    const auto shown = m_reactiveUI->GetLuaState()->GetValue("data.play.configPath");
    const std::string path = shown.is<std::string>() ? shown.as<std::string>() : "";
    if (m_playSession.IsSelected(conf.GetResources(), path))
    {
        return true; // Start() reads it again.
    }
    return m_playSession.SelectConfig(conf.GetResources(), path);
}

void Editor::UpdatePlayStatus()
{
    if (!m_reactiveUI || !m_reactiveUI->GetLuaState()) return;
    auto state = m_reactiveUI->GetLuaState();
    const auto previous = state->GetValue("data.play.status");
    if (!previous.is<std::string>() || previous.as<std::string>() != m_playSession.GetStatus())
    {
        state->SetValue("data.play.status", m_playSession.GetStatus());
        state->SetValue("data.play.running", m_playSession.IsRunning());
        state->SetValue("data.play.selectedConfig", m_playSession.GetConfigPath());
        state->MarkDirty();
    }
}

bool Editor::IsObjectShown() const
{
    return m_selectedEntityId != ENTITY_NULL && !IsEffectsTabOpen() && !IsLightTabOpen() && IsSceneViewOpen();
}

bool Editor::IsSceneViewOpen() const
{
    const auto view = m_reactiveUI->GetLuaState()->GetValue("data.activeView");
    return view.is<std::string>() && view.as<std::string>() == "scene";
}

std::string Editor::GetInspectorTab() const
{
    const auto tab = m_reactiveUI->GetLuaState()->GetValue("data.inspectorTab");
    return tab.is<std::string>() ? tab.as<std::string>() : "";
}

std::optional<size_t> Editor::GetSelectedEffect() const
{
    const int selected = m_reactiveUI->GetLuaState()->GetValue("data.effects.selected").as<int>();
    if (selected < 0 || static_cast<size_t>(selected) >= m_sceneSession.GetEffects().size())
    {
        return std::nullopt;
    }
    return static_cast<size_t>(selected);
}

void Editor::UpdateEffects()
{
    auto state = m_reactiveUI->GetLuaState();
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    const auto effects = m_sceneSession.GetEffects();
    m_knownEffectErrors = m_viewport->GetEffects().GetErrors();

    sol::table list = lua.create_table();
    for (size_t i = 0; i < effects.size(); ++i)
    {
        list.add(lua.create_table_with("index", static_cast<int>(i), "name", effects[i].name, "on", effects[i].enabled,
                                       "next", static_cast<int>(i) + 1, "last", i + 1 == effects.size(),
                                       "wrong", !GetEffectError(effects[i]).empty()));
    }
    // After an undo there can be fewer effects than before.
    const int selected = state->GetValue("data.effects.selected").as<int>();
    state->SetValue("data.effects.selected", std::clamp(selected, 0, std::max(static_cast<int>(effects.size()) - 1, 0)));
    state->SetValue("data.effects.list", list);

    // The picture after one of the effects, for as long as this tab is open.
    int upTo = state->GetValue("data.effects.upTo").as<int>();
    if (upTo >= static_cast<int>(effects.size()))
    {
        upTo = -1; // After the last one is after all of them.
    }
    state->SetValue("data.effects.upTo", upTo);
    m_viewport->SetEffectsShown(IsEffectsTabOpen() && upTo >= 0 ? std::make_optional(static_cast<size_t>(upTo)) : std::nullopt);

    const auto shown = GetSelectedEffect();
    m_codePanel.Show(shown ? effects[*shown].name : std::string());
    if (IsInCode() && !m_codePanel.IsShown())
    {
        m_reactiveUI->DispatchEvent("click", "focusInput('')", {});
    }
}

void Editor::ShowEffectChoices(const std::string &kind)
{
    auto state = m_reactiveUI->GetLuaState();
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    sol::table choices = lua.create_table();
    if (kind == "effect")
    {
        for (const auto &name : EffectSettings::ListEffects(conf.GetResources()))
        {
            choices.add(lua.create_table_with("id", name, "label", name, "hint", EffectSettings::Describe(conf.GetResources(), name)));
        }
    }
    else if (kind == "preset")
    {
        for (const auto &preset : EffectPreset::List(conf.GetResources()))
        {
            choices.add(lua.create_table_with("id", preset.id, "label", preset.label, "hint", preset.hint));
        }
    }
    state->SetValue("data.effects.adding", kind);
    state->SetValue("data.effects.choices", choices);
    state->MarkDirty();
}

std::string Editor::GetEffectError(const SceneEffect &effect)
{
    const auto &errors = m_viewport->GetEffects().GetErrors();
    const std::string error = m_effectSettings.GetError(effect, conf.GetResources());
    const auto drawing = errors.find(effect.name);
    return error.empty() && drawing != errors.end() ? drawing->second : error;
}

void Editor::OnEffectCodeChanged(const std::string &name)
{
    m_effectSettings.Clear();
    for (const auto &effect : m_sceneSession.GetEffects())
    {
        if (name.empty() || name == effect.name)
        {
            m_viewport->GetEffects().Reload(effect.name);
        }
    }
    UpdateControls();
}

void Editor::EditEffects(bool changed, size_t selected)
{
    m_reactiveUI->GetLuaState()->SetValue("data.effects.selected", static_cast<int>(selected));
    if (changed)
    {
        RenderSystem::SetEnvironment(SceneEnvironment::FromScene(m_sceneSession.Snapshot()));
    }
    UpdateSceneStatus();
    UpdateControls();
}

std::vector<EditorSetting> Editor::GetShownSettings()
{
    if (IsEffectsTabOpen())
    {
        const auto selected = GetSelectedEffect();
        return selected ? m_effectSettings.Get(m_sceneSession.GetEffects()[*selected], conf.GetResources())
                        : std::vector<EditorSetting>();
    }
    if (IsLightTabOpen())
    {
        return LightSettings::Get(m_sceneSession.Snapshot(), RenderSystem::GetSkySun().has_value());
    }
    const auto object = m_authoredEntities.find(m_selectedEntityId);
    if (object == m_authoredEntities.end())
    {
        return {};
    }
    std::vector<EditorSetting> settings = PictureSettings::Get(m_sceneSession.GetComponent(object->second, "Sprite"));
    const auto ofScript = m_scriptPreview.GetSettings(object->second);
    settings.insert(settings.end(), ofScript.begin(), ofScript.end());
    return settings;
}

void Editor::UpdateControls()
{
    UpdateEffects();
    auto state = m_reactiveUI->GetLuaState();
    std::string owner;
    std::string problem;
    if (const auto selected = GetSelectedEffect(); IsEffectsTabOpen())
    {
        const auto effects = m_sceneSession.GetEffects();
        owner = selected ? "effect " + std::to_string(*selected) + " " + effects[*selected].name : "effects";
        // The shader panel shows every mistake at its line. The controls would jump up and down while one types there.
        const auto mistakes = ShaderMistake::Read(selected && !m_codePanel.IsShown() ? GetEffectError(effects[*selected]) : "");
        if (!mistakes.empty())
        {
            const int line = mistakes.front().line;
            problem = (line > 0 ? "Line " + std::to_string(line) + " of the code: " : "") + mistakes.front().text;
        }
    }
    else if (IsLightTabOpen())
    {
        owner = "light";
    }
    else if (const auto object = m_authoredEntities.find(m_selectedEntityId); object != m_authoredEntities.end())
    {
        owner = object->second;
        problem = m_scriptPreview.GetError(owner);
    }

    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    sol::table list = lua.create_table();
    std::map<std::string, std::string> channels;
    const auto settings = GetShownSettings();
    for (const auto &setting : settings)
    {
        channels[setting.control.key] = std::to_string(static_cast<int>(std::lround(setting.across * 255.0)));
    }
    for (const auto &[control, value, across, authored] : settings)
    {
        sol::table row = lua.create_table();
        row["key"] = control.key;
        row["group"] = control.group;
        row["value"] = value;
        row["authored"] = authored;
        row["channel"] = control.channel;
        // A color is three rows. The first has the name and shows the color.
        const bool continued = control.channel == "g" || control.channel == "b";
        row["label"] = continued ? "" : control.label;
        row["hint"] = continued ? "" : control.hint;
        if (control.channel == "r")
        {
            const std::string color = control.key.substr(0, control.key.size() - 1);
            row["color"] = "rgb(" + channels[color + "r"] + ", " + channels[color + "g"] + ", " + channels[color + "b"] + ")";
        }
        switch (control.kind)
        {
        case SettingControl::Kind::Slider:
        {
            char percent[16];
            std::snprintf(percent, sizeof(percent), "%.1f", across * 100.0);
            row["kind"] = "slider";
            row["percent"] = percent;
            break;
        }
        case SettingControl::Kind::Choice:
        {
            row["kind"] = "choice";
            sol::table options = lua.create_table();
            for (const auto &[option, label] : control.options)
            {
                options.add(lua.create_table_with("id", control.key + "=" + option, "label", label, "on", option == value));
            }
            row["options"] = options;
            break;
        }
        case SettingControl::Kind::Text:
            row["kind"] = "text";
            break;
        }
        list.add(row);
    }
    state->SetValue("data.controls.all", list);
    state->SetValue("data.controls.error", problem);
    if (owner != m_controlsOwner)
    {
        m_controlsOwner = owner;
        CallUIMethod("startControls");
    }
    CallUIMethod("refreshControls");
}

std::optional<SettingControl> Editor::FindControl(const std::string &key)
{
    for (const auto &setting : GetShownSettings())
    {
        if (setting.control.key == key)
        {
            return setting.control;
        }
    }
    return std::nullopt;
}

bool Editor::SetControl(const std::string &key, const std::optional<std::string> &value)
{
    if (const auto effect = GetSelectedEffect(); IsEffectsTabOpen())
    {
        YAML::Node fields;
        fields[key] = value ? YAML::Node(*value) : YAML::Node(YAML::NodeType::Null);
        const bool set = effect && m_sceneSession.SetEffect(conf.GetResources(), *effect, fields);
        EditEffects(set, effect.value_or(0));
        return set;
    }
    if (IsLightTabOpen())
    {
        const bool set = m_sceneSession.SetEnvironment(key, LightSettings::Change(m_sceneSession.Snapshot(), key, value));
        if (set)
        {
            RenderSystem::SetEnvironment(SceneEnvironment::FromScene(m_sceneSession.Snapshot()));
        }
        UpdateSceneStatus();
        UpdateControls();
        return set;
    }
    if (PictureSettings::IsKey(key))
    {
        return SetPictureControl(key, value);
    }
    const auto selected = m_authoredEntities.find(m_selectedEntityId);
    if (selected == m_authoredEntities.end())
    {
        return false;
    }
    const bool set = m_sceneSession.SetScriptField(selected->second, conf.GetResources(), key, value);
    if (set)
    {
        ShowScripts();
    }
    UpdateSceneStatus();
    UpdateControls();
    return set;
}

bool Editor::SetPictureControl(const std::string &key, const std::optional<std::string> &value)
{
    const auto selected = m_authoredEntities.find(m_selectedEntityId);
    if (selected == m_authoredEntities.end())
    {
        return false;
    }
    const std::string name = selected->second;
    const auto before = m_sceneSession.GetComponent(name, "Sprite");
    const auto fields = PictureSettings::Change(before, key, value);
    bool changes = false;
    for (const auto &field : fields)
    {
        const auto was = before[field.first.as<std::string>()];
        changes = changes || (field.second.IsNull() ? static_cast<bool>(was) : !was || was.Scalar() != field.second.Scalar());
    }
    if (!changes)
    {
        return true;
    }
    // Only this object's picture is made again, so that a drag stays smooth in a large scene.
    std::optional<Sprite> sprite;
    const bool set = m_sceneSession.SetComponent(name, conf.GetResources(), "Sprite", fields,
                                                 [&](const YAML::Node &scene, std::string &error)
    {
        try
        {
            for (const auto &object : scene["scene"]["objects"])
            {
                for (const auto &component : object["components"])
                {
                    if (object["name"].as<std::string>() == name && component["type"].as<std::string>("") == "Sprite")
                    {
                        sprite = SpriteSystem::Create(conf.GetResources(), SpriteSettings::Read(component));
                    }
                }
            }
        }
        catch (const std::exception &exception)
        {
            error = exception.what();
        }
        return sprite.has_value();
    }, key);
    if (set)
    {
        m_registry->RegisterComponent<Sprite>(m_selectedEntityId, *sprite);
    }
    UpdateSceneStatus();
    UpdateControls();
    if (!set)
    {
        m_reactiveUI->GetLuaState()->SetValue("data.controls.error", m_sceneSession.GetError());
    }
    return set;
}

void Editor::ApplyControlDrag()
{
    if (!m_heldAcross)
    {
        return;
    }
    const double across = *m_heldAcross;
    m_heldAcross.reset();
    if (const auto control = FindControl(m_heldControl))
    {
        SetControl(m_heldControl, control->At(across));
    }
}

void Editor::EndControlDrag()
{
    ApplyControlDrag();
    m_heldControl.clear();
    m_sceneSession.EndEditGroup();
}

bool Editor::ApplyControlText()
{
    auto state = m_reactiveUI->GetLuaState();
    const auto control = FindControl(state->GetValue("data.controls.editing").as<std::string>());
    if (!control)
    {
        return true;
    }
    std::string error;
    const auto value = control->FromTyping(state->GetValue("data.controls.text").as<std::string>(), conf.GetResources(), error);
    if (!value)
    {
        state->SetValue("data.controls.error", error);
        state->MarkDirty();
        return false;
    }
    m_sceneSession.EndEditGroup();
    return SetControl(control->key, *value);
}

bool Editor::ApplyTypedText()
{
    if (m_focusedInputField == "data.controls.text")
    {
        return ApplyControlText();
    }
    return m_focusedInputField != "data.objectName" || ApplyObjectName();
}

void Editor::PlaceCamera()
{
    m_view->SetHome(GetSceneCamera());
    m_view->Reset();
    ShowViewMoved();
}

void Editor::ShowScripts()
{
    ScriptPreview::Surroundings surroundings;
    surroundings.camera = GetSceneCamera().position;
    for (const auto &[id, name] : m_authoredEntities)
    {
        surroundings.objects[name] = id;
    }
    m_scriptPreview.Show(m_sceneSession.Snapshot(), conf.GetResources(), surroundings);
    m_viewport->SetSelectedParts(m_scriptPreview.GetCreated(m_registry->GetEntityName(m_selectedEntityId)));
}

SceneCamera Editor::GetSceneCamera() const
{
    const auto wanted = m_sceneSession.Snapshot()["editorCamera"];
    if (const auto camera = m_sceneSession.GetCamera(); camera && !wanted)
    {
        return *camera;
    }
    SceneCamera camera;
    glm::vec3 &position = camera.position = SceneViewport::DefaultCameraPosition;
    const char *axes[] = {"x", "y", "z"};
    for (int i = 0; wanted && wanted.IsMap() && i < 3; ++i)
    {
        position[i] = wanted[axes[i]].as<float>(position[i]);
    }
    return camera;
}
