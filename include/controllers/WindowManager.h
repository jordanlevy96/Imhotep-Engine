/**
 * @file WindowManager.h
 * @brief Window, OpenGL context and input: the only door to the windowing library
 */

#pragma once

#include "util/InputEvent.h"

#include <glad/glad.h>

#include <vector>
#include <string>
#include <unordered_set>

class WindowHost;
struct GLFWwindow; // Named only for the private members below; include GLFW in WindowManager.cpp alone.

/**
 * @brief Window manager singleton handling window lifecycle and input
 *
 * Creates the window and OpenGL context, manages window state, and dispatches
 * input events using a multi-tiered priority system.
 *
 * GLFW does the work, and WindowManager.cpp is the only file that calls it. Code that needs
 * something from the window asks this class, so the library can change in one place.
 *
 * **Input Dispatch Architecture (Priority Order):**
 * 1. **C++ Handlers** (LIFO): Registered via `RegisterInputHandler()`
 *    - Handlers called in reverse registration order
 *    - First handler to return true consumes event
 * 2. **Lua Event Queue**: Events not consumed by C++ go to `ScriptManager::ProcessInput()`
 * 3. **UI Events**: Specific UI elements trigger ReactiveUI event handlers
 *
 * **Supported input types:**
 * - Keyboard (key press/release/repeat)
 * - Mouse clicks (Click + MouseButton events)
 * - Mouse movement
 * - Window resize
 * - Scroll wheel
 * - Character input (text fields)
 *
 * @see InputEvent.h for detailed input architecture documentation
 * @see ScriptManager for Lua event queue processing
 * @see ReactiveUI::DispatchEvent() for UI-specific event handling
 */
class WindowManager
{
public:
    /**
     * @brief Get singleton instance
     * @return Reference to WindowManager singleton
     */
    static WindowManager &GetInstance()
    {
        static WindowManager instance;
        return instance;
    }

    WindowManager(WindowManager const &) = delete;
    void operator=(WindowManager const &) = delete;

    /**
     * @brief Create the window and its OpenGL context
     * @param width Initial window width
     * @param height Initial window height
     * @return true if initialization succeeded
     * @note Creates an OpenGL 4.1 Core Profile context
     */
    bool Initialize(int const width, int const height);

    /**
     * @brief Create the window without showing it, for runs nobody watches (call before Initialize)
     */
    void SetHidden(bool hidden) { m_hidden = hidden; }

    /**
     * @brief Put something else in the window's place, such as the editor's view (call before Initialize)
     * @param host Must outlive Shutdown(). The window stays hidden and only gives it OpenGL.
     */
    void SetHost(WindowHost *host);

    /**
     * @brief Destroy the window and shut the windowing library down
     */
    void Shutdown();

    /**
     * @brief Signal window to close (exits main loop)
     */
    void CloseWindow();

    /// True between a successful Initialize() and Shutdown().
    bool HasWindow() const { return m_window != nullptr; }

    /// True once the user or CloseWindow() asked to close, and whenever there is no window.
    bool ShouldClose() const;

    /// Forget a close request, e.g. when the editor has unsaved changes.
    void CancelClose();

    /// Read waiting OS events and dispatch them to the input handlers. Main thread only.
    void PollEvents();

    /// Show the frame that was just drawn. Does nothing without a window.
    void SwapBuffers();

    /// Wait for the display's refresh on SwapBuffers() (true), or never wait (false).
    void SetVSync(bool enabled);

    /**
     * @brief Fill the display the window is on, or go back to the window as it was
     * @note Keeps the display's resolution. Does nothing without a window, or for a hidden one.
     */
    void SetFullscreen(bool enabled);

    bool IsFullscreen() const;

    /**
     * @brief Get current window dimensions
     * @return vec2 (width, height) in window coordinates, the units of mouse positions; (0, 0) without a window
     */
    glm::vec2 GetSize() const;

    /**
     * @brief Get the drawable size in pixels, larger than GetSize() on Retina/HiDPI displays
     * @return (0, 0) without a window
     */
    glm::ivec2 GetFramebufferSize() const;

    /**
     * @brief Framebuffer pixels per window unit: 2 on Retina displays, 1 on standard ones and without a window
     */
    float GetPixelRatio() const;

    /**
     * @brief Test aid: report another GetPixelRatio(), as if the same framebuffer were on a Retina display
     * @param ratio Pixels per window unit; 0 goes back to the display's own ratio
     * @note GetSize() and mouse positions change to match. The framebuffer keeps its size.
     */
    void SetSimulatedPixelRatio(float ratio) { m_simulatedPixelRatio = ratio > 0.0f ? ratio : 0.0f; }

    /// Text on the system clipboard, or "" when it holds none.
    std::string GetClipboardText() const;

    void SetClipboardText(const std::string &text);

    /**
     * @brief Register C++ input handler with LIFO priority
     * @param handler Callback that returns true to consume event
     * @return Handler ID for unregistration
     *
     * @note Handlers are called in REVERSE registration order (LIFO - Last In, First Out).
     *       Handlers registered later have higher priority and are called first.
     *       This allows UI layers to intercept events before game logic.
     *
     * @note First handler to return true consumes the event, stopping further propagation.
     *       Events not consumed by any C++ handler are queued to Lua via ScriptManager.
     *
     * @par Example Priority:
     * @code
     * id1 = RegisterInputHandler(gameHandler);   // Called 3rd (lowest priority)
     * id2 = RegisterInputHandler(uiHandler);     // Called 2nd
     * id3 = RegisterInputHandler(editorHandler); // Called 1st (highest priority)
     * @endcode
     *
     * @see InputEvent.h for full input architecture documentation
     * @see UnregisterInputHandler() to remove handlers
     */
    size_t RegisterInputHandler(InputHandler handler);

    /**
     * @brief Unregister input handler by ID
     * @param id Handler ID from RegisterInputHandler
     */
    void UnregisterInputHandler(size_t id);

    /**
     * @brief Poll whether a key is currently pressed
     * @param keyName Key name string (e.g., "LEFT", "RIGHT", "DOWN")
     * @return true if the key is currently held down
     */
    bool IsKeyPressed(const std::string &keyName) const;

    /// Poll whether a mouse button (MouseButtons) is held down. It counts from a press over the window.
    bool IsMousePressed(int button) const { return button >= 0 && button < 32 && ((m_mouseButtons >> button) & 1u) != 0; }

    /// Where the mouse was last seen, in window units from the top left.
    glm::vec2 GetCursor() const { return m_cursor; }

    /**
     * @brief Name scripts and handlers see for a windowing-library key code
     * @return "UNKNOWN" for a key without a name, never an empty string
     */
    static const std::string &KeyName(int keyCode);

    // --- Input from elsewhere: tests, and a WindowHost ---

    /// Suppresses physical key/click/cursor/scroll input; disabling clears held-key overrides.
    void EnableTestInputOverrides(bool enabled);

    bool ShouldIgnorePhysicalInput() const { return m_testInputOverridesEnabled; }

    /// Calls while overrides are disabled have no effect.
    void SetTestKeyPressed(const std::string &keyName, bool pressed);

    /// Input that reaches the same handlers as the real mouse and keyboard. Positions are in window units.
    void SendTestCursor(glm::vec2 position) { EmitCursor(position); }
    void SendTestMouseButton(glm::vec2 position, bool pressed, int button = 0, int mods = 0);
    void SendTestScroll(glm::vec2 offset) { EmitScroll(offset); }

    /// Presses a key by KeyName(), or repeats it; mods are InputMods, action is one of InputActions.
    void SendTestKey(const std::string &keyName, int mods = 0, int action = InputActions::Press);

    /// Types text into whatever takes characters.
    void SendTestText(const std::string &text);

    /// Tells every handler that the window has another size, in framebuffer pixels.
    void SendResize(glm::ivec2 framebuffer);

private:
    WindowManager() {};

    GLFWwindow *m_window = nullptr;
    WindowHost *m_host = nullptr; ///< In the window's place, or nullptr

    /// Keyboard callback (dispatches to ScriptManager)
    static void key_callback(GLFWwindow *window, int key, int scancode, int action, int mods);

    /// Mouse button callback
    static void click_callback(GLFWwindow *window, int button, int action, int mods);

    /// Cursor position callback
    static void cursorPos_callback(GLFWwindow *window, double xpos, double ypos);

    /// Framebuffer resize callback
    static void resize_callback(GLFWwindow *window, int in_width, int in_height);

    /// Scroll wheel callback
    static void scroll_callback(GLFWwindow *window, double xoffset, double yoffset);

    /// Character input callback (for text fields)
    static void char_callback(GLFWwindow *window, unsigned int codepoint);

    /// Offer an event to the C++ handlers, newest first. True once one consumes it.
    bool DispatchToHandlers(const InputEvent &event);

    /// DispatchToHandlers(), then the Lua queue if nothing consumed the event.
    void DispatchInput(const InputEvent &event);

    void EmitMouseButton(glm::vec2 position, int button, int action, int mods);
    void EmitCursor(glm::vec2 position);
    void EmitScroll(glm::vec2 offset);

    /// GLFW window units to the units GetSize() reports (they differ only with a simulated pixel ratio).
    glm::vec2 FromNative(glm::vec2 native) const;

    /// Input handler storage (handler ID, callback)
    std::vector<std::pair<size_t, InputHandler>> m_inputHandlers;

    float m_simulatedPixelRatio = 0.0f; ///< 0: use the display's own

    glm::vec2 m_cursor = glm::vec2(0.0f);
    unsigned m_mouseButtons = 0; ///< A bit for each button held down
    bool m_testInputOverridesEnabled = false;
    std::unordered_set<std::string> m_testPressedKeys;

    /// Next handler ID for registration
    size_t m_nextHandlerId = 0;

    /// Place and size to go back to from full screen, in the window library's units
    glm::ivec2 m_windowedPosition = glm::ivec2(0);
    glm::ivec2 m_windowedSize = glm::ivec2(0);

    bool m_isShutdown = false;
    bool m_hidden = false;
    bool m_vsync = true;
};
