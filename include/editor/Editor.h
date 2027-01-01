/** @file Editor.h Editor application controller. */
#pragma once

#include "controllers/EngineCore.h"
#include "controllers/WindowManager.h"
#include "controllers/Registry.h"
#include "systems/HTMLRendererMT.h"
#include "systems/ReactiveUI.h"
#include "systems/LuaUIState.h"
#include "util/Logger.h"
#include "editor/EditorCamera.h"
#include "editor/SceneViewport.h"
#include "editor/TransformGizmo.h"
#include "editor/CodePanel.h"
#include "editor/ElementHandles.h"
#include "editor/ElementStyle.h"
#include "editor/EffectSettings.h"
#include "editor/GameView.h"
#include "editor/ScreenLines.h"
#include "editor/ScriptPreview.h"
#include "editor/UIPage.h"
#include "editor/UITemplateManager.h"
#include "editor/SceneSession.h"
#include "editor/PlaySession.h"
#include "editor/PictureThumbnail.h"
#include "editor/TableEdit.h"
#include "editor/EditorSnapshotIpc.h"
#include "perf/SystemTimings.h"
#include <unordered_map>
#include "util/Config.h"
#include "util/FrameTiming.h"
#include <chrono>
#include <limits>
#include <mutex>
#include <optional>
#include <thread>

/** Editor window and authoring controller. */
class Editor
{
public:
    static Editor &GetInstance()
    {
        static Editor instance;
        return instance;
    }

    Editor(Editor const &) = delete;
    void operator=(Editor const &) = delete;

    /// Empty endpoint disables IPC; otherwise a Unix socket under an owner-only directory (macOS/Linux only).
    /// Opens scenePath, or the scene editor.lua names when it is empty.
    bool Initialize(const std::string &snapshotIpcEndpoint = "", const std::string &scenePath = "");

    void Run();

    /// One pass of Run()'s loop: input, updates, drawing. False once the editor should close.
    bool RunFrame();

    void Shutdown();

    /**
     * Render-test mode: optionally select the authored object named @p selectName or open the inspector's tab
     * @p inspectorTab, run @p frames fixed-step frames, wait for the UI to catch up, and save the final frame as a PPM at @p outputPath.
     */
    bool RunRenderCapture(const std::string &outputPath, const std::string &selectName, const std::string &inspectorTab, int frames);

    /// Owner-thread only; false if no scene is open or called from another thread.
    bool TryGetAuthoredSceneSnapshot(SceneSession::AuthoredSnapshot &snapshot, std::string &error) const;

    /// Owner-thread only. Answers a snapshot, or applies a live edit (from MCP) to the open scene
    /// through the shared undo history and refreshes the viewport and inspector. Edits must name the
    /// current document identity and revision. On success, snapshot holds the state after the request.
    bool HandleLiveEditorRequest(const EditorSnapshotIpc::Request &request,
                                 SceneSession::AuthoredSnapshot &snapshot, std::string &error);

    /// Owner-thread only. Answers every socket request: captures and timings as data replies,
    /// everything else through HandleLiveEditorRequest.
    bool HandleLiveEditorReply(const EditorSnapshotIpc::Request &request, EditorSnapshotIpc::Reply &reply);

    /// Owner-thread only. Draws a frame and encodes the whole window, or only the scene viewport, as PNG.
    bool CaptureFramePNG(bool viewportOnly, std::string &png, std::string &error);

    /// The camera of the scene view.
    const Camera *GetCamera() const { return m_camera; }

    /// Recent per-system frame timings (rolling window of FrameTimingWindow frames) as JSON.
    std::string FrameTimingsJson() const;

    /// Frames kept for FrameTimingsJson (about ten seconds at 60 FPS).
    static constexpr size_t FrameTimingWindow = 600;


private:
    Editor() = default;
    ~Editor() { Shutdown(); }
    void Render();
    void LoadEditorUI();
    void UpdateSceneTree();
    /// Keeps the side panels to a share of the window, which may have changed size.
    void UpdatePanelLimit();
    /// The mouse wheel over the left panel scrolls the object list, and over the inspector the script settings.
    bool HandleScroll(const InputEvent &event);
    float GetInspectorWidth() const; ///< Of the right panel, in window units
    /// Calls one of the page's own Lua methods (res/ui/state/editor.lua) and redraws the page.
    template <typename... Args> void CallUIMethod(const char *name, Args &&...args);
    void UpdateSystems(double deltaTime);
    bool HandleEditorInput(const InputEvent &event);
    bool HandleTextInput(const InputEvent &event);
    bool HandleUIClick(float x, float y, int button);
    /// Closes the editor, or asks what to do first when the scene has unsaved changes.
    void RequestQuit();
    void SetQuitDialogOpen(bool open);
    bool IsQuitDialogOpen() const;
    /// A menu or dialog is drawn over the scene viewport, so clicks there belong to it.
    bool IsOverlayOpen() const;
    bool IsSceneViewOpen() const;
    /// Pixel of the scene view under a place in the window, or none when something else is there.
    std::optional<glm::ivec2> ToViewport(const glm::vec2 &at);
    /// Dragging in the scene view moves what it holds of the selected object. Elsewhere it turns the view, or slides it
    /// with another button or Shift.
    bool HandleViewDrag(const InputEvent &event);
    /// The scene view as the selected object's handles need it.
    GizmoView GetGizmoView() const;
    /// The same place in window units from the scene view's top left corner, also outside of it.
    glm::vec2 InView(const glm::vec2 &at) const;
    /// Where the scene file has the selected object, or none.
    /// Where the selected object is, if moving it would show.
    std::optional<ObjectPlace> GetSelectedPlace();
    /// Starts to drag the selected object, if that or one of its handles is under the mouse.
    bool GrabObject(const glm::vec2 &at);
    /// Puts the held object where the mouse last was. Runs once per frame, however often the mouse moved.
    void ApplyObjectDrag();
    void EndObjectDrag();
    /// Hands the selected object's arrows and rings to the viewport.
    void ShowHandles();
    /// What the view turns around and zooms to: the selected object, or else where most of the scene is.
    glm::vec3 GetViewTarget() const;
    /// What the scene view draws for an object: its own mesh and what its script made.
    std::vector<EntityID> GetShownParts(EntityID authored) const;
    /// Around all of that, for the selected object.
    SceneViewport::Ball GetSelectedBall() const;
    void LookAtSelected();
    /// Between a view with perspective and one without.
    void TogglePerspective();
    /// Writes the view's place into the scene as the one the game starts with, or takes that out of the scene.
    void SetGameCamera(bool on);
    /// Back to where the scene opened: its editorCamera, its camera, or the usual place.
    void ResetView();
    /// Tells the page whether there is a way back to offer.
    void ShowViewMoved();
    /// An object is selected and the inspector shows it.
    bool IsObjectShown() const;
    void SelectEntity(EntityID entityId);
    /// The scene's object that an entity stands for: the object itself, or the one whose script made it.
    EntityID GetAuthoredEntity(EntityID entityId) const;
    /// Nothing in the scene view moves with this object, because its script puts what it shows in a place of its own.
    bool IsPlacedByScript(EntityID authored) const;
    /// Selects what someone clicked on, and shows it in the inspector. What a script created stands for its object.
    void PickEntity(EntityID entityId);
    void UpdateInspector();
    void ApplyInspectorEdits();

    // --- The UI view (EditorUIView.cpp): a game's pages, with their code, values and screens ---
    bool IsUIViewOpen() const;
    void AddUIPageMethods(sol::table methods);
    /// Runs every frame: notices that the view was opened or left.
    void UpdateUIView();
    /// Lists the pages of the game that the Game tab has, and opens one: that one, or the one the game starts with.
    void OpenUIPages(const std::string &name = "");
    void OpenUIPage(const std::string &name);
    /// Shows the open page as it is now, with its screens and values.
    void ShowUIPage();
    /// Places a picture with the shape of the game's window in the middle of a rectangle (framebuffer pixels).
    void FitUIPage(int &x, int &y, int &width, int &height) const;
    void DrawUIPage(int fbX, int fbY, int fbWidth, int fbHeight, bool overScene);

    // --- The element of the page that is selected in the picture (EditorUIElement.cpp) ---
    /// The page as it was last drawn, with the code it was made from
    struct PageShot
    {
        std::shared_ptr<const PageCode> code;
        PageElements elements;
    };
    /// A page's elements with the code as it is now, which may be newer
    struct ElementView
    {
        PageCode code;
        PageElements page;
        int element = -1;
    };
    void AddUIElementMethods(sol::table methods);
    /// The renderer's next page tells where its elements are.
    void WatchPage();
    /// Runs every frame: follows the drawn page and the mouse.
    void UpdateUIElement();
    bool HandlePageMouse(const InputEvent &event);
    /// A place in the window as one in the picture, in window units, or nothing outside of it
    std::optional<glm::vec2> ToPage(const glm::vec2 &at) const;
    float GetPageScale() const; ///< Window units for each CSS pixel in the picture
    void SelectElement(int element);
    int GetElement() const; ///< The selected one's place in the drawn page, or -1
    bool IsElementTabOpen() const;
    /// Empty while the code and the picture don't fit together, as while one types a new rule
    std::optional<ElementView> LookAtElement();
    bool SetElement(const ElementStyle::Values &values);
    void ApplyElementDrag();
    void EndElementDrag();
    /// Names what is selected, where its code is, and what else changes with it.
    void ShowElement();
    void ShowElementTag();
    std::vector<ScreenLine> GetElementLines() const;

    // --- Playing (EditorPlay.cpp): the game in the scene view, or in a window of its own ---
    void AddPlayMethods(sol::table methods);
    /// Plays the scene as it is now, with everything that isn't saved yet.
    void Play(bool inView);
    void StopPlay();
    /// Ctrl/Cmd+P and its variants: play or stop, pause, one tick. False for other keys.
    bool HandlePlayKey(const std::string &key, int mods);
    /// Gives the game what belongs to it. Gets every event before the rest of the editor.
    bool HandlePlayInput(const InputEvent &event);
    /// Runs every frame, before drawing.
    void UpdatePlay();
    void ShowPlay();
    /// The game takes the place of the scene in the view.
    bool IsGameShown() const { return m_gameView.HasPicture() && IsSceneViewOpen(); }
    /// A place in the window as one in the game's picture, from 0 to 1. Outside of the picture it is outside of that.
    glm::vec2 InGame(const glm::vec2 &at) const;
    GameView m_gameView;
    std::string m_playProblem; ///< Why the last game ended, if that wasn't on purpose. Until the user puts it away.

    // --- The tables view (EditorTables.cpp): a game's data tables as sheets, with a row's fields in the right panel ---
    bool IsTablesViewOpen() const;
    void AddTableMethods(sol::table methods);
    /// Runs every frame: notices that the view was opened or left, or has another size.
    void UpdateTablesView();
    /// The tables of the game with this configuration, for the view and for scripts and pages in the editor
    void LoadTables(const std::string &config);
    void ReloadTables();
    std::string GetTableFolder() const;
    /// A table's text is another one now.
    void OnTableChanged();
    /// Lets the scene's scripts read the changed tables.
    void ShowTablesInScene();
    const DataTable *GetOpenTable() const;
    void OpenTable(const std::string &name);
    void SelectCell(const std::string &row, const std::string &column);
    void MoveCell(int across, int down);
    /// Shows the part of the right panel that has this column.
    void ShowGroupOf(const std::string &column);
    /// Starts typing in the selected cell, over what it says or behind that, or flips it. False if its controls are elsewhere.
    bool EditCell(bool replace);
    /// Ends typing in a row's field and keeps what was typed. False if that can't be.
    bool TakeTypedCell();
    bool HandleTableKey(const std::string &key, int mods);
    /// Puts a change into the files, as one step of undo with others since StartStep(). False if there is a reason not to.
    bool TakeTableChange(const TableEdit::Change &change);
    void StepTables(bool redo);
    bool CreateTable();
    bool CreateColumn();
    /// What the list of pictures shows now. Another text means another list.
    std::string GetPictureFilter() const;
    void ShowTablePictures();
    /// What is wrong with the selected row there, or empty
    std::string GetFieldMistake(const std::string &column) const;
    /// Shows the open table as it is now, with its mistakes and the selected row's fields.
    void ShowTables();
    void ShowSheet(const DataTable &table, const std::map<std::pair<std::string, std::string>, std::string> &mistakes);
    bool MeasureSheet();
    /// Undo, Redo and Save go to files, not to the scene.
    bool IsFileViewOpen() const { return IsUIViewOpen() || IsTablesViewOpen(); }

    /// The game's window in framebuffer pixels, which a game's page takes for CSS pixels
    glm::ivec2 GetUIPageSize() const;
    bool IsGameSceneOpen() const;
    /// The game's scene shows behind the page.
    bool IsGameSceneShown() const;

    /// Opens the scene at the path in the page. The path of a game's folder opens the scene the game starts with.
    void OpenSceneDocument(bool discardEdits = false);
    /// Looks files up in this game's folder first from now on. Empty: only in the engine's res/.
    void SetGamePath(const std::string &folder);
    /// Shows the game of conf.GamePath in the page, with its config for Play and its templates, if it isn't @p before.
    void ShowGame(const std::string &before);
    void CreateSceneDocument(bool discardEdits = false);
    void AddSceneObject();
    void DeleteSelectedObject();
    /// Opens the selected object's name for typing.
    void EditObjectName();
    /// Takes over the typed name. False when the scene refuses it, which leaves the field open.
    bool ApplyObjectName();
    void AssignSceneComponent(bool luaScript);
    /// Gives the selected object this picture, in place of the one it has.
    void AssignPicture(const std::string &file);
    /// Lists the pictures in the resource folder while the Picture tab shows, or those with the typed text in their name.
    void UpdatePictureChoices();
    /// Changes one setting of the selected object's picture. No value takes it out of the scene.
    bool SetPictureControl(const std::string &key, const std::optional<std::string> &value);
    /// Lists the settings the inspector shows: those of the light, of the selected effect, or of the selected object's script.
    void UpdateControls();
    std::vector<EditorSetting> GetShownSettings();
    /// The inspector shows the scene's effects, not an object.
    bool IsEffectsTabOpen() const { return GetInspectorTab() == "effects"; }
    /// The inspector shows the scene's light, not an object.
    bool IsLightTabOpen() const { return GetInspectorTab() == "light"; }
    std::string GetInspectorTab() const;
    /// Place of the selected effect in the scene's list, or none.
    std::optional<size_t> GetSelectedEffect() const;
    /// Fills the list on the effects tab.
    void UpdateEffects();
    /// Lists what can be added: every effect ("effect"), every preset ("preset"), or nothing ("").
    void ShowEffectChoices(const std::string &kind);
    /// The cursor is in the shader panel's code, so keys go there.
    bool IsInCode() const { return m_focusedInputField == CodePanel::Field; }
    /// Offers the code of what shows: the selected effect's, or the UI page's.
    void ShowCode();
    std::vector<std::string> GetWatchedCode() const;
    std::vector<CodeMistake> GetCodeMistakes(const std::string &path);
    /// Draws what a file is for again, and lists its settings.
    void OnCodeChanged(const std::string &path);
    /// The effects that use a file, or all of them.
    void ReloadEffects(const std::string &path = "");
    /// Runs every frame, before drawing.
    void UpdateCode();
    /// Undo and Redo for what the open view edits
    void StepHistory(bool redo);
    bool HasUnsavedChanges() const { return m_sceneSession.IsDirty() || !m_codePanel.GetUnsaved().empty(); }
    /// Runs one change to the scene's effects, selects the effect at @p selected and shows the result.
    void EditEffects(bool changed, size_t selected);
    /// Why an effect can't be drawn as the scene asks, from its file or from the graphics driver.
    std::string GetEffectError(const SceneEffect &effect);
    /// Gives a setting a value in the scene, or with none goes back to the script's or shader's own, and shows the result.
    bool SetControl(const std::string &key, const std::optional<std::string> &value);
    std::optional<SettingControl> FindControl(const std::string &key);
    /// Moves the held slider to where the mouse last was. Runs once per frame, however often the mouse moved.
    void ApplyControlDrag();
    void EndControlDrag();
    /// Takes over the text typed into a setting. False when it isn't valid, which leaves the field open.
    bool ApplyControlText();
    /// Takes over text that waits for Enter: a setting's or an object's name. False when it isn't valid.
    bool ApplyTypedText();
    /// Puts the camera where the scene file wants the editor to look from.
    void PlaceCamera();
    /// Where the scene file wants the editor to look from, which is where its game does.
    SceneCamera GetSceneCamera() const;
    /// Shows what the scene's scripts have for the scene view, as the scene is now.
    void ShowScripts();
    // Swap authored preview entities only after the session accepts the candidate.
    bool ApplySceneOperation(const std::function<bool(const SceneSession::PreparePreview &)> &operation,
                             const std::string &selectedName = "");
    /// Undoes (or redoes) one authored scene edit and rebuilds the preview entities.
    bool StepSceneHistory(bool redo);
    /// Puts an object's preview entity where the authored scene has the object.
    void ShowAuthoredTransform(EntityID entity, const std::string &name);
    /// The same after an outside edit, and in the inspector.
    void SyncAuthoredPosition(const std::string &name);
    void SaveSceneDocument(bool saveAs = false);
    void UpdateSceneStatus();
    // Negative index adds; otherwise direction is -1/0/+1 for move up/remove/move down.
    void EditSceneModules(int index, int direction);
    void ToggleSceneCapability(const std::string &name);
    /// Takes the configuration the Game page shows. False if it can't be used; the play status then says why.
    bool SelectGameConfig();
    PlaySession m_playSession;
    SceneSession m_sceneSession;
    ScriptPreview m_scriptPreview;
    EffectSettings m_effectSettings;
    CodePanel m_codePanel;
    bool m_codeHeld = false;             ///< The mouse button went down in the code and is still held
    std::map<std::string, std::string> m_knownEffectErrors; ///< Those the inspector knows; drawing finds them
    std::string m_controlsOwner;         ///< Object or effect whose settings the inspector last showed
    struct ColorPick ///< The color picker that is open
    {
        std::string key;     ///< Of the setting
        std::string written; ///< What it last gave the setting
        glm::vec4 hue{0.0f}; ///< ColorText::ToHue. A gray has no hue of its own, so the picker keeps it.
        std::string held;    ///< Part that the mouse holds: field, hue or solid
        std::optional<glm::vec2> next; ///< Across and down on that part
    };
    std::optional<ColorPick> m_colorPick;
    void AddColorMethods(sol::table methods);
    void ApplyColorPick();
    /// The picker's places and colors for the page, or nil if it isn't open for this setting
    sol::object ShowColorPick(const EditorSetting &setting);

    std::string m_heldControl;           ///< Setting whose slider the mouse holds
    std::optional<double> m_heldAcross;  ///< Where the mouse is on it, until ApplyControlDrag()
    EditorSnapshotIpc m_snapshotIpc;
    std::unordered_map<EntityID, std::string> m_authoredEntities;

    // Configuration
    Config conf;
    std::string m_engineGameConfig; ///< Config that Play used before a game with its own folder was opened

    // Core engine helper
    EngineCore m_core;

    // Singletons (references to engine systems)
    WindowManager *m_windowManager = nullptr;
    Registry *m_registry = nullptr;
    HTMLRendererMT *m_htmlRenderer = nullptr;
    ReactiveUI *m_reactiveUI = nullptr;
    Camera *m_camera = nullptr;

    // Editor-specific systems
    SceneViewport *m_viewport = nullptr;
    UITemplateManager *m_templateManager = nullptr;

    // Editor state
    bool m_initialized = false;
    mutable std::mutex m_snapshotOwnerMutex;
    std::thread::id m_editorThreadId;
    bool m_shouldClose = false;
    EntityID m_selectedEntityId = ENTITY_NULL;

    // Timing for game loop (FrameTiming manages timing internally)
    std::optional<FrameTiming> m_timing; ///< Set by Initialize(), because creating one needs the logger
    double m_delta = 0.0;

    // Input handler IDs
    size_t m_keyboardHandlerId = std::numeric_limits<size_t>::max();
    size_t m_clickHandlerId = std::numeric_limits<size_t>::max();
    size_t m_scrollHandlerId = std::numeric_limits<size_t>::max();
    size_t m_viewDragHandlerId = std::numeric_limits<size_t>::max();
    size_t m_playHandlerId = std::numeric_limits<size_t>::max();
    glm::vec2 m_cursor{0.0f};  ///< Window units
    float m_scrollRows = 0.0f; ///< Part of a row still to scroll

    /// A mouse button that went down in the scene view and is still held.
    struct ViewDrag
    {
        int button = 0;
        bool slides = false;
        glm::vec2 start{0.0f}; ///< Window units
        glm::vec2 last{0.0f};
        glm::vec3 ahead{0.0f}; ///< Point the view turns around
        bool moved = false;
        bool onNothing = false; ///< There is no object where it went down
    };
    /// The selected object, or one of its handles, while the mouse holds it.
    struct ObjectDrag
    {
        TransformDrag drag;
        glm::vec2 start{0.0f};         ///< Window units
        std::optional<glm::vec2> next; ///< Where the mouse went, until ApplyObjectDrag()
        bool moved = false;
    };
    std::optional<EditorCamera> m_view;
    std::optional<ObjectDrag> m_objectDrag;
    std::optional<ObjectPlace> m_selectedPlace; ///< Of the entity and scene revision below, to read the scene only once
    std::pair<EntityID, uint64_t> m_selectedPlaceOf{ENTITY_NULL, 0};
    std::optional<ViewDrag> m_viewDrag;

    // The UI view
    UIPage m_uiPage;
    std::map<std::string, UIPage::Files> m_uiPages; ///< Of the game, by name
    Config m_pageGame;                              ///< Its window and first scene
    std::unique_ptr<HTMLRendererMT> m_pageRenderer; ///< Apart from the editor's own page, whose style it must not get
    bool m_uiViewShown = false;
    struct ShotBox ///< Where the thread that draws the page leaves what it found
    {
        std::mutex mutex;
        std::shared_ptr<const PageShot> shot;
    };
    std::shared_ptr<ShotBox> m_shots = std::make_shared<ShotBox>();
    std::shared_ptr<const PageShot> m_shot;
    std::shared_ptr<const PageCode> m_elementCode; ///< That m_element is a place in
    struct SelectedElement
    {
        size_t source = 0; ///< Where its tag is in the HTML
        int copy = 0;
    };
    std::optional<SelectedElement> m_element;
    bool m_onlyThisElement = false;
    int m_elementUnderMouse = -1;
    std::optional<ElementHandle> m_handleUnderMouse;
    struct HeldElement
    {
        std::optional<ElementHandle> handle; ///< Nothing: a click that may select
        glm::vec2 start{0.0f};               ///< In the picture
        std::optional<glm::vec2> next;
        std::optional<ElementDrag> drag;
        bool single = false;
        bool size = false;
        bool moved = false;
    };
    std::optional<HeldElement> m_heldElement;
    std::unique_ptr<ScreenLines> m_pageLines;
    std::optional<Camera> m_cameraBefore;           ///< The scene view's, while the UI view looks as the game does
    std::optional<EditorCamera> m_viewBefore;

    struct TableView
    {
        DataTables tables;
        std::string folder;        ///< In the game's folder
        std::string table;         ///< Names of what is open and selected
        std::string row;
        std::string column;
        int rowPlace = 0;
        int firstRow = 0;          ///< That shows
        int firstColumn = 0;       ///< The same, after the name
        glm::ivec2 size{0};        ///< Room for the sheet, in window units
        float pixelRatio = 1.0f;
        std::string pictureFilter;
        std::string error;         ///< Why the last change was not made
        bool shown = false;
        bool follows = false;      ///< The selected cell must come into view.
        bool inCell = false;       ///< Typing started in the sheet, where keys go on to the next cell.
        bool taking = false;       ///< Several files are changing.
        bool stale = false;        ///< The scene's scripts have older tables.
    };
    TableView m_tableView;
    PictureThumbnail m_thumbnails;

    std::optional<std::string> m_pictureFilter; ///< What the Picture tab lists files for, or nothing while it is closed

    // Text input state
    std::string m_focusedInputField; // Lua path to focused input field (e.g., "data.ui.newName")
    size_t m_cursorPos = 0;          // Cursor position within focused field
    size_t m_selectionStart = 0;     // Selection start (or same as cursorPos if no selection)
    size_t m_selectionEnd = 0;       // Selection end

    // Cached viewport rectangle (framebuffer coords, top-left origin).
    bool m_viewportRectValid = false;
    int m_viewportRectX = 0;
    int m_viewportRectY = 0;
    int m_viewportRectW = 0;
    int m_viewportRectH = 0;
    bool m_viewportDrawn = false; ///< Whether the last Render() drew the scene viewport

    // Rolling per-system timings for the MCP read_editor_timing tool.
    imhotep::perf::SystemTimings m_frameTimings;
};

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
