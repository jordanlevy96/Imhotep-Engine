/** @file EditorPlay.cpp Playing the scene: in the scene view, or in a window of its own. */
#include "editor/Editor.h"

#include "util/ConfigLoader.h"
#include "util/Logger.h"

#include <filesystem>

void Editor::AddPlayMethods(sol::table methods)
{
    methods["selectGameConfig"] = [this](sol::table) { SelectGameConfig(); };
    methods["playInView"] = [this](sol::table) { Play(true); };
    methods["playInWindow"] = [this](sol::table) { Play(false); };
    methods["stopPlay"] = [this](sol::table) { StopPlay(); };
    // The click on the button took the keyboard from the game.
    methods["pausePlay"] = [this](sol::table)
    {
        m_gameView.SetPaused(!m_gameView.IsPaused());
        m_gameView.SetFocused(true);
    };
    methods["tickPlay"] = [this](sol::table)
    {
        m_gameView.Tick();
        m_gameView.SetFocused(true);
    };
    methods["closePlayProblem"] = [this](sol::table) { m_playProblem.clear(); };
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

void Editor::Play(bool inView)
{
    StopPlay();
    if ((m_focusedInputField == "data.controls.text" || m_focusedInputField == "data.objectName") && !ApplyTypedText())
    {
        return; // What is being typed isn't valid; its error shows.
    }
    m_reactiveUI->DispatchEvent("click", "focusInput('')", {});

    const ResourceFolders resources = conf.GetResources();
    std::string error;
    Config game;
    PlayRequest request;
    try
    {
        request.scenePath = m_sceneSession.GetPath();
        if (m_sceneSession.IsDirty() || request.scenePath.empty())
        {
            request.sceneText = m_sceneSession.GetText();
        }
        request.drafts = m_codePanel.GetDrafts();
        request.executable = IMHOTEP_PLAY_EXECUTABLE;
        request.workingDirectory = std::filesystem::current_path().string();
    }
    catch (const std::exception &exception)
    {
        error = exception.what();
    }
    if (error.empty() && !SelectGameConfig())
    {
        error = m_playSession.GetStatus();
    }
    if (error.empty() && inView)
    {
        if (!ConfigLoader::LoadConfig(resources.Find(m_playSession.GetConfigPath()), game))
        {
            error = "The game's configuration can't be read.";
        }
        else if (m_gameView.Open({game.WindowWidth, game.WindowHeight}, m_windowManager->GetPixelRatio(), error))
        {
            request.view = &m_gameView.GetLink();
        }
    }
    if (error.empty() && !m_playSession.Start(request))
    {
        error = m_playSession.GetStatus();
    }
    if (!error.empty())
    {
        m_gameView.Close();
        m_playProblem = error;
        return;
    }
    if (inView)
    {
        m_gameView.OnStarted();
        m_gameView.SetFocused(true);
        m_reactiveUI->GetLuaState()->SetValue("data.activeView", "scene");
    }
}

void Editor::StopPlay()
{
    m_playSession.Stop();
    m_gameView.Close();
    m_playProblem.clear();
}

void Editor::UpdatePlay()
{
    const auto isKeyDown = [this](const std::string &key) { return m_windowManager->IsKeyPressed(key); };
    if (m_gameView.IsFocused() && (!IsSceneViewOpen() || IsOverlayOpen()))
    {
        m_gameView.SetFocused(false); // The keys are for what is over the game.
    }
    m_playSession.Poll();
    m_gameView.Update(m_windowManager->GetPixelRatio(), isKeyDown);
    if (m_gameView.IsOpen() && !m_playSession.IsRunning())
    {
        // The update above got its last words, because they arrived before it ended.
        m_gameView.Close();
        if (m_playSession.HasFailed())
        {
            const std::string &reason = m_gameView.GetFirstError();
            m_playProblem = m_playSession.GetStatus() + (reason.empty() ? "" : "\n" + reason);
        }
    }
    UpdateLiveValues();
    ShowPlay();
}

void Editor::UpdateLiveValues()
{
    const bool live = IsObjectLive();
    const auto object = m_authoredEntities.find(m_selectedEntityId);
    m_gameView.Watch(live && object != m_authoredEntities.end() ? object->second : "");
    if (live != m_objectLive)
    {
        m_objectLive = live;
        if (m_focusedInputField == "data.controls.text" || m_focusedInputField == "data.objectName")
        {
            // What is being typed was for the other one: the scene, or the game.
            m_reactiveUI->DispatchEvent("click", "focusInput('')", {});
        }
        m_gameView.TakeNews();
        live ? UpdateControls() : RestartControls();
    }
    else if (m_gameView.TakeNews() && live)
    {
        UpdateControls();
    }
}

void Editor::ShowPlay()
{
    auto state = m_reactiveUI->GetLuaState();
    const auto show = [&](const std::string &name, const auto &value)
    {
        const std::string path = "data.play." + name;
        using Value = std::decay_t<decltype(value)>;
        const auto before = state->GetValue(path);
        if (!before.template is<Value>() || before.template as<Value>() != value)
        {
            state->SetValue(path, value);
            state->MarkDirty();
        }
    };
    std::string note;
    if (m_gameView.IsOpen())
    {
        note = !m_gameView.HasPicture()  ? "The game is starting."
               : m_gameView.IsPaused()   ? "Paused. Step goes on for one tick."
               : m_gameView.IsFocused()  ? "The keyboard is the game's. Click outside of the game to get it back."
                                         : "Click the game to give it the keyboard.";
    }
    std::string problem = m_playProblem;
    if (const int errors = m_gameView.GetErrorCount(); m_gameView.IsOpen() && errors > 0)
    {
        problem = m_gameView.GetFirstError();
        if (errors > 1)
        {
            problem += "\nand " + std::to_string(errors - 1) + " more, in " + m_playSession.GetLogPath();
        }
    }
    show("status", m_playSession.GetStatus());
    show("running", m_playSession.IsRunning());
    show("selectedConfig", m_playSession.GetConfigPath());
    show("inView", m_gameView.IsOpen());
    show("paused", m_gameView.IsPaused());
    show("live", m_objectLive);
    show("note", note);
    show("problem", problem);
}

bool Editor::HandlePlayKey(const std::string &key, int mods)
{
    if (key != "P" || (mods & (InputMods::Control | InputMods::Super)) == 0 || IsOverlayOpen())
    {
        return false;
    }
    if ((mods & InputMods::Shift) != 0)
    {
        m_gameView.SetPaused(!m_gameView.IsPaused());
    }
    else if ((mods & InputMods::Alt) != 0)
    {
        m_gameView.Tick();
    }
    else if (m_playSession.IsRunning())
    {
        StopPlay();
    }
    else
    {
        Play(true);
    }
    return true;
}

glm::vec2 Editor::InGame(const glm::vec2 &at) const
{
    const GameView::Rect picture =
        m_gameView.Fit({m_viewportRectX, m_viewportRectY, m_viewportRectW, m_viewportRectH});
    return (at * m_windowManager->GetPixelRatio() - glm::vec2(picture.x, picture.y)) /
           glm::vec2(picture.width, picture.height);
}

bool Editor::HandlePlayInput(const InputEvent &event)
{
    if (!m_gameView.IsOpen() || !IsSceneViewOpen())
    {
        return false;
    }
    const auto isInPicture = [](const glm::vec2 &place)
    { return place.x >= 0.0f && place.y >= 0.0f && place.x < 1.0f && place.y < 1.0f; };

    switch (event.type)
    {
    case InputTypes::Key:
    {
        const auto &key = std::get<std::string>(event.input);
        // The editor keeps its own play keys, and the one that quits it.
        const bool command = (event.mods & (InputMods::Control | InputMods::Super)) != 0;
        if (!m_gameView.IsFocused() || (command && (key == "P" || key == "Q")))
        {
            return false;
        }
        m_gameView.Send(event, {});
        return true;
    }
    case InputTypes::Char:
        if (m_gameView.IsFocused())
        {
            m_gameView.Send(event, {});
        }
        return m_gameView.IsFocused();
    case InputTypes::MouseButton:
    {
        const auto mouse = std::get<glm::vec4>(event.input);
        const glm::vec2 at(mouse);
        if (static_cast<int>(mouse.w) == InputActions::Release)
        {
            const bool held = m_gameView.HoldsMouse();
            if (held)
            {
                m_gameView.Send(event, InGame(at));
            }
            return held;
        }
        const bool inView = ToViewport(at).has_value();
        m_gameView.SetFocused(inView);
        if (inView && !m_focusedInputField.empty())
        {
            m_reactiveUI->DispatchEvent("click", "focusInput('')", {});
        }
        if (inView && isInPicture(InGame(at)))
        {
            m_gameView.Send(event, InGame(at));
        }
        return inView;
    }
    case InputTypes::Click:
        return ToViewport(glm::vec2(std::get<glm::vec3>(event.input))).has_value(); // The button's press was enough.
    case InputTypes::Cursor:
    {
        const auto at = std::get<glm::vec2>(event.input);
        if (m_gameView.HoldsMouse() || (ToViewport(at) && isInPicture(InGame(at))))
        {
            m_gameView.Send(event, InGame(at));
        }
        return false; // The page needs it too.
    }
    case InputTypes::Scroll:
        if (!ToViewport(m_cursor))
        {
            return false;
        }
        if (isInPicture(InGame(m_cursor)))
        {
            m_gameView.Send(event, {});
        }
        return true;
    default:
        return false;
    }
}
