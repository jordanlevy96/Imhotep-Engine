/**
 * @file Game.h
 * @brief Main game singleton and game loop controller
 */

#pragma once

#include "Camera.h"
#include "controllers/WindowManager.h"
#include "controllers/Registry.h"
#include "controllers/EngineCore.h"
#include "systems/HTMLRendererMT.h"
#include "systems/SceneTarget.h"
#include "util/Config.h"
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#ifdef USE_PYTHON_SCRIPTING
#include <pybind11/pybind11.h>
#endif

class FrameTiming;

/**
 * @brief How fast game time passes relative to real time
 *
 * A faster speed runs more fixed ticks per frame, each exactly as long as at normal speed.
 */
enum class SimulationSpeed
{
    PAUSED = 0,  ///< Game paused (0x speed)
    SLOW = 1,    ///< Half speed (0.5x)
    NORMAL = 2,  ///< Real time (1x speed, default)
    FAST = 3,    ///< Double speed (2x)
    FASTER = 4,  ///< Triple speed (3x)
    FASTEST = 5, ///< 5x speed
    UNCAPPED = 6 ///< As fast as FrameTiming::MaxGameDelta allows (15 ticks a frame at 60 Hz)
};

/**
 * @brief Game loop behavior mode
 *
 * Determines coupling between simulation and rendering.
 */
enum class GameMode
{
    FIXED,   ///< Fixed timestep, tight coupling (Tetris, platformers, action)
    VARIABLE ///< Variable speed, decoupled rendering (strategy, RTS, 4X)
};

/**
 * @brief What one frame adds to the game
 */
struct FrameStep
{
    double realMs; ///< Real time since the last frame: Game::delta, for the camera and input
    double gameMs; ///< Game time since the last frame: how far tweens move
    int ticks;     ///< Script ticks due
    double tickMs; ///< Length of one script tick
};

/// What the game does next, when something outside of it decides that
enum class FrameCommand
{
    Run,    ///< An ordinary frame
    Tick,   ///< A frame of exactly one tick, however much time has passed
    Redraw, ///< The same picture again, such as at another size
    Wait    ///< Nothing
};

/**
 * @brief Main game singleton managing game loop and core systems
 *
 * Coordinates initialization, main loop, rendering, and shutdown.
 * Game time can be paused or sped up in either loop mode (SetSimulationSpeed).
 *
 * Uses EngineCore for common initialization to reduce duplication with Editor.
 *
 * **Initialization order:**
 * 1. LoadConfig() - Parse settings.yaml
 * 2. EngineCore initialization (Logger, Window, HTML Renderer)
 * 3. Camera, Registry (ECS), ScriptManager (Lua/Python)
 * 4. UI template loading
 *
 * **Game loop modes:**
 * - FIXED: One frame per screen refresh (default)
 * - VARIABLE: Simulation runs between frames, drawing is capped at conf.targetFPS
 */
class Game
{
public:
    Config conf;                  ///< Application configuration
    Camera *cam;                  ///< 3D camera (nullptr if not using 3D)
    HTMLRendererMT *htmlRenderer; ///< Multi-threaded HTML renderer
    double delta = 0;             ///< Real time since last frame (ms), also while paused
    double gameDelta = 0;         ///< Game time the last frame added (ms); 0 while paused
    Registry *registry;           ///< Entity Component System registry
    WindowManager *windowManager; ///< Window and input manager
    ScriptManager *scriptManager; ///< Lua/Python script manager

    /**
     * @brief Get singleton instance
     * @return Reference to Game singleton
     * @note Defined in Game.cpp so every module (including the Python
     *       `engine` extension) shares the one instance that lives in core.
     */
    static Game &GetInstance();

#ifdef USE_PYTHON_SCRIPTING
    /**
     * @brief Get Python-wrapped singleton instance
     * @return Python object wrapping Game instance
     * @note Used for Python bindings, maintains reference semantics
     */
    static py::object GetPyInstance()
    {
        static py::object instance = py::cast(&GetInstance(), py::return_value_policy::reference);
        return instance;
    }
#endif

    Game(Game const &) = delete;
    void operator=(Game const &) = delete;

    /**
     * @brief Initialize all engine systems
     * @return true if initialization succeeded, false on failure
     * @note Loads config from settings.yaml, initializes logging, window, systems
     */
    bool Initialize(const std::string& configPath);

    /**
     * @brief Shutdown all engine systems and cleanup resources
     */
    void Shutdown();

    /**
     * @brief Start main game loop (blocks until window closes)
     * @note Dispatches to RunFixedLoop() or RunVariableLoop() based on GameMode
     */
    void Run();

    /**
     * @brief Ask this before each frame of Run() what to do, such as to stop the whole game while someone looks at it
     *
     * Unlike Pause(), nothing goes on while it says Wait: no input, menus or camera. It should not return at once then.
     * The game keeps to its FIXED loop.
     */
    void SetFrameControl(std::function<FrameCommand()> control) { m_frameControl = std::move(control); }

    /**
     * @brief Run a fixed number of frames then return (for smoke testing)
     * @param count Number of frames to run
     */
    void RunFrames(int count);

    /**
     * @brief Advance one frame at the current speed: poll events, input, fixed-step scripts, tweens, hierarchy, render, swap
     * @param timing FIXED frame timing that measures the frame and counts its ticks
     */
    void StepFrame(FrameTiming &timing);

    /**
     * @brief AdvanceSimulation(), then render and swap
     * @note Does not poll events; StepFrame and CaptureFrame do that first.
     */
    void AdvanceFrame(const FrameStep &step);

    /**
     * @brief Advance the game without drawing: input, script ticks with their tweens, hierarchy
     *
     * Tweens advance after each tick, so a sped-up frame gives the scripts the same order of
     * events as the same ticks at normal speed. While paused, only input and hierarchy run.
     * A pause made by a script ends the frame's game time after the tick it was made in; one
     * made by input starts with the next frame.
     */
    void AdvanceSimulation(const FrameStep &step);

    /**
     * @brief Render the current frame (sky, background, scene, UI) without swapping buffers
     */
    void Render();

    /**
     * @brief Swap buffers and finish the current frame
     */
    void EndFrame();

    /**
     * @brief Check whether the window has been asked to close
     */
    bool ShouldClose();

    /**
     * @brief Signal window to close (exits game loop)
     */
    void CloseWindow();

    /**
     * @brief Enable test mode (skips splash minimum display time; also for a game that plays in the editor)
     * @param enabled true to skip splash branding delay
     */
    void SetTestMode(bool enabled) { m_testMode = enabled; }

    /**
     * @brief Check whether test mode is enabled
     */
    bool IsTestMode() const { return m_testMode; }

    /**
     * @brief Seed Lua's math.random before the scene loads (call before Initialize)
     */
    void SetRandomSeed(std::uint32_t seed) { m_core.SetLuaRandomSeed(seed); }

    /**
     * @brief Load this scene (relative to res/) instead of the config's scenePath (call before Initialize)
     */
    void SetSceneOverride(const std::string &scenePath) { m_core.SetSceneOverride(scenePath); }

    /**
     * @brief Use this strength for the scene's bloom, adding one if it has none; 0 for none (call before Initialize)
     */
    void SetGlowStrength(float strength) { m_glowStrength = strength; }

    /**
     * @brief Run @p frames frames of one fixed simulation tick each (none while paused), then save the next frame as a PNG
     * @return false with a message on stderr if the frame could not be read or written
     */
    bool CaptureFrame(const std::string &outputPath, int frames);

    /**
     * @brief Run up to @p ticks fixed simulation ticks back to back at any speed setting, drawing nothing
     * @param beforeTick Called with each tick's number, counted from 1, before it runs
     * @return Ticks run; fewer than @p ticks if the game closed its window or paused itself
     */
    int PlayTicks(int ticks, const std::function<void(int)> &beforeTick);

    /**
     * @brief Set how fast game time passes; any speed but PAUSED also ends a pause
     */
    void SetSimulationSpeed(SimulationSpeed speed);

    /// Stop game time. Input, the camera and the UI keep running.
    void Pause() { SetSimulationSpeed(SimulationSpeed::PAUSED); }

    /// Go back to the speed the game had before the pause
    void Resume();

    /// Pause, or resume if paused
    void TogglePause();

    bool IsPaused() const { return m_simSpeed == SimulationSpeed::PAUSED; }

    /**
     * @brief Get current simulation speed setting
     * @return Current SimulationSpeed enum value
     */
    SimulationSpeed GetSimulationSpeed() const { return m_simSpeed; }

    /**
     * @brief Get numeric simulation multiplier (0.0 = paused, 1.0 = normal)
     * @return Multiplier value based on current SimulationSpeed
     */
    float GetSimulationMultiplier() const;

    /**
     * @brief Set game loop behavior mode
     * @param mode FIXED (action) or VARIABLE (strategy)
     */
    void SetGameMode(GameMode mode) { m_gameMode = mode; }

    /**
     * @brief Get current game loop mode
     * @return Current GameMode enum value
     */
    GameMode GetGameMode() const { return m_gameMode; }

private:
    Game() {};

    /**
     * @brief Game loop with one frame per screen refresh
     */
    void RunFixedLoop();

    /**
     * @brief Game loop with simulation and drawing at separate rates
     */
    void RunVariableLoop();

    /// One tick at any speed setting, or none while the game has paused itself
    FrameStep GetOneTick() const;

    /**
     * @brief Update FPS counter for display
     */
    void TrackFPS();

    /// Core engine helper
    EngineCore m_core;

    /// Smooths the edges of the 3D scene; the UI is drawn over it
    SceneTarget m_sceneTarget;
    std::optional<float> m_glowStrength; ///< Replaces the scene's
    double m_effectSeconds = 0.0;        ///< Game time for screen effects that move

    SimulationSpeed m_simSpeed = SimulationSpeed::NORMAL;    ///< Current sim speed
    SimulationSpeed m_resumeSpeed = SimulationSpeed::NORMAL; ///< Speed to go back to after a pause
    GameMode m_gameMode = GameMode::FIXED;                   ///< Current loop mode
    std::function<FrameCommand()> m_frameControl;            ///< Set by SetFrameControl()
    bool m_testMode = false;                                 ///< Skip splash delay in test mode

    /// Keeps the camera's aspect ratio in step with the window
    size_t m_resizeHandlerId = std::numeric_limits<size_t>::max();

    /// FPS tracking
    int m_frameCount = 0;                                           ///< Frames since last FPS update
    double m_fpsTime = 0.0;                                         ///< Accumulated time for FPS calc
    std::chrono::high_resolution_clock::time_point m_fpsUpdateTime; ///< Last FPS update timestamp
};
