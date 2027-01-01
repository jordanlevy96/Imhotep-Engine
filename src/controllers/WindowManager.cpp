/** @file WindowManager.cpp Window lifecycle and input dispatch. The only file that uses GLFW. */

#include "controllers/WindowManager.h"
#include "controllers/ScriptManager.h"
#include "controllers/WindowHost.h"

#include <GLFW/glfw3.h>

#include <iostream>

// Handlers and scripts see Imhotep's numbers, which match GLFW's, so events pass through unchanged.
static_assert(InputMods::Shift == GLFW_MOD_SHIFT && InputMods::Control == GLFW_MOD_CONTROL &&
              InputMods::Alt == GLFW_MOD_ALT && InputMods::Super == GLFW_MOD_SUPER);
static_assert(InputActions::Release == GLFW_RELEASE && InputActions::Press == GLFW_PRESS &&
              InputActions::Repeat == GLFW_REPEAT);
static_assert(MouseButtons::Left == GLFW_MOUSE_BUTTON_LEFT && MouseButtons::Right == GLFW_MOUSE_BUTTON_RIGHT &&
              MouseButtons::Middle == GLFW_MOUSE_BUTTON_MIDDLE);

static const std::unordered_map<int, std::string> keyMap = {
    // Alphabet
    {GLFW_KEY_A, "A"},
    {GLFW_KEY_B, "B"},
    {GLFW_KEY_C, "C"},
    {GLFW_KEY_D, "D"},
    {GLFW_KEY_E, "E"},
    {GLFW_KEY_F, "F"},
    {GLFW_KEY_G, "G"},
    {GLFW_KEY_H, "H"},
    {GLFW_KEY_I, "I"},
    {GLFW_KEY_J, "J"},
    {GLFW_KEY_K, "K"},
    {GLFW_KEY_L, "L"},
    {GLFW_KEY_M, "M"},
    {GLFW_KEY_N, "N"},
    {GLFW_KEY_O, "O"},
    {GLFW_KEY_P, "P"},
    {GLFW_KEY_Q, "Q"},
    {GLFW_KEY_R, "R"},
    {GLFW_KEY_S, "S"},
    {GLFW_KEY_T, "T"},
    {GLFW_KEY_U, "U"},
    {GLFW_KEY_V, "V"},
    {GLFW_KEY_W, "W"},
    {GLFW_KEY_X, "X"},
    {GLFW_KEY_Y, "Y"},
    {GLFW_KEY_Z, "Z"},

    // Numbers
    {GLFW_KEY_0, "0"},
    {GLFW_KEY_1, "1"},
    {GLFW_KEY_2, "2"},
    {GLFW_KEY_3, "3"},
    {GLFW_KEY_4, "4"},
    {GLFW_KEY_5, "5"},
    {GLFW_KEY_6, "6"},
    {GLFW_KEY_7, "7"},
    {GLFW_KEY_8, "8"},
    {GLFW_KEY_9, "9"},

    // Function Keys
    {GLFW_KEY_F1, "F1"},
    {GLFW_KEY_F2, "F2"},
    {GLFW_KEY_F3, "F3"},
    {GLFW_KEY_F4, "F4"},
    {GLFW_KEY_F5, "F5"},
    {GLFW_KEY_F6, "F6"},
    {GLFW_KEY_F7, "F7"},
    {GLFW_KEY_F8, "F8"},
    {GLFW_KEY_F9, "F9"},
    {GLFW_KEY_F10, "F10"},
    {GLFW_KEY_F11, "F11"},
    {GLFW_KEY_F12, "F12"},
    {GLFW_KEY_F13, "F13"},
    {GLFW_KEY_F14, "F14"},
    {GLFW_KEY_F15, "F15"},
    {GLFW_KEY_F16, "F16"},
    {GLFW_KEY_F17, "F17"},
    {GLFW_KEY_F18, "F18"},
    {GLFW_KEY_F19, "F19"},
    {GLFW_KEY_F20, "F20"},
    {GLFW_KEY_F21, "F21"},
    {GLFW_KEY_F22, "F22"},
    {GLFW_KEY_F23, "F23"},
    {GLFW_KEY_F24, "F24"},
    {GLFW_KEY_F25, "F25"},

    // Navigation Keys
    {GLFW_KEY_UP, "UP"},
    {GLFW_KEY_DOWN, "DOWN"},
    {GLFW_KEY_LEFT, "LEFT"},
    {GLFW_KEY_RIGHT, "RIGHT"},
    {GLFW_KEY_PAGE_UP, "PAGE_UP"},
    {GLFW_KEY_PAGE_DOWN, "PAGE_DOWN"},
    {GLFW_KEY_HOME, "HOME"},
    {GLFW_KEY_END, "END"},

    // Modifier Keys
    {GLFW_KEY_LEFT_SHIFT, "LEFT_SHIFT"},
    {GLFW_KEY_RIGHT_SHIFT, "RIGHT_SHIFT"},
    {GLFW_KEY_LEFT_CONTROL, "LEFT_CONTROL"},
    {GLFW_KEY_RIGHT_CONTROL, "RIGHT_CONTROL"},
    {GLFW_KEY_LEFT_ALT, "LEFT_ALT"},
    {GLFW_KEY_RIGHT_ALT, "RIGHT_ALT"},
    {GLFW_KEY_LEFT_SUPER, "LEFT_SUPER"},
    {GLFW_KEY_RIGHT_SUPER, "RIGHT_SUPER"},

    // Other Keys
    {GLFW_KEY_SPACE, "SPACE"},
    {GLFW_KEY_ENTER, "ENTER"},
    {GLFW_KEY_ESCAPE, "ESCAPE"},
    {GLFW_KEY_BACKSPACE, "BACKSPACE"},
    {GLFW_KEY_TAB, "TAB"},
    {GLFW_KEY_DELETE, "DELETE"},
    {GLFW_KEY_INSERT, "INSERT"},

    // Numpad Keys
    {GLFW_KEY_KP_0, "KP_0"},
    {GLFW_KEY_KP_1, "KP_1"},
    {GLFW_KEY_KP_2, "KP_2"},
    {GLFW_KEY_KP_3, "KP_3"},
    {GLFW_KEY_KP_4, "KP_4"},
    {GLFW_KEY_KP_5, "KP_5"},
    {GLFW_KEY_KP_6, "KP_6"},
    {GLFW_KEY_KP_7, "KP_7"},
    {GLFW_KEY_KP_8, "KP_8"},
    {GLFW_KEY_KP_9, "KP_9"},
    {GLFW_KEY_KP_DIVIDE, "KP_DIVIDE"},
    {GLFW_KEY_KP_MULTIPLY, "KP_MULTIPLY"},
    {GLFW_KEY_KP_SUBTRACT, "KP_SUBTRACT"},
    {GLFW_KEY_KP_ADD, "KP_ADD"},
    {GLFW_KEY_KP_DECIMAL, "KP_DECIMAL"},
    {GLFW_KEY_KP_EQUAL, "KP_EQUAL"},
    {GLFW_KEY_KP_ENTER, "KP_ENTER"},

    // Special Characters and Keys
    {GLFW_KEY_APOSTROPHE, "APOSTROPHE"},
    {GLFW_KEY_COMMA, "COMMA"},
    {GLFW_KEY_MINUS, "MINUS"},
    {GLFW_KEY_PERIOD, "PERIOD"},
    {GLFW_KEY_SLASH, "SLASH"},
    {GLFW_KEY_SEMICOLON, "SEMICOLON"},
    {GLFW_KEY_EQUAL, "EQUAL"},
    {GLFW_KEY_LEFT_BRACKET, "LEFT_BRACKET"},
    {GLFW_KEY_RIGHT_BRACKET, "RIGHT_BRACKET"},
    {GLFW_KEY_BACKSLASH, "BACKSLASH"},
    {GLFW_KEY_GRAVE_ACCENT, "GRAVE_ACCENT"},

    // Number Lock and Caps Lock
    {GLFW_KEY_CAPS_LOCK, "CAPS_LOCK"},
    {GLFW_KEY_SCROLL_LOCK, "SCROLL_LOCK"},
    {GLFW_KEY_NUM_LOCK, "NUM_LOCK"},

    // Media Keys
    {GLFW_KEY_PAUSE, "PAUSE"},
    {GLFW_KEY_PRINT_SCREEN, "PRINT_SCREEN"},
    {GLFW_KEY_MENU, "MENU"},

    // Other
    {GLFW_KEY_UNKNOWN, "UNKNOWN"},
    {GLFW_KEY_WORLD_1, "WORLD_1"},
    {GLFW_KEY_WORLD_2, "WORLD_2"}};

const std::string &WindowManager::KeyName(int keyCode)
{
    static const std::string unknown = "UNKNOWN";
    const auto it = keyMap.find(keyCode);
    return it != keyMap.end() ? it->second : unknown;
}

// Reverse map: string name → GLFW key code (built once from keyMap)
static const std::unordered_map<std::string, int> reverseKeyMap = []()
{
    std::unordered_map<std::string, int> m;
    for (const auto &[code, name] : keyMap)
    {
        m[name] = code;
    }
    return m;
}();

void error_callback(int error, const char *description)
{
    fprintf(stderr, "GLFW Error %d: %s\n", error, description);
}

void WindowManager::SetHost(WindowHost *host)
{
    m_host = host;
    m_hidden = host != nullptr;
}

bool WindowManager::Initialize(int const width, int const height)
{
    m_isShutdown = false;

    glfwSetErrorCallback(error_callback);

    // Wayland is not fully supported in GLFW
    // this will force using X11 on wayland (XWayland)
#ifdef __linux__
    std::cout << "linux detected, using x11" << std::endl;
    glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
#endif

    if (m_hidden)
    {
        // macOS: no menu bar or Dock icon, so a hidden run does not take focus. Ignored elsewhere.
        glfwInitHint(GLFW_COCOA_MENUBAR, GLFW_FALSE);
    }

    if (!glfwInit())
    {
        std::cerr << "Failed to initialize GLFW" << std::endl;
        return false;
    }
    std::cout << "INIT - GLFW: SUCCESS" << std::endl;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
    glfwWindowHint(GLFW_VISIBLE, m_hidden ? GLFW_FALSE : GLFW_TRUE);

    m_window = glfwCreateWindow(width, height, "Game", nullptr, nullptr);
    if (!m_window)
    {
        std::cerr << "Failed to create GLFW window" << std::endl;
        glfwTerminate();
        return false;
    }

    glfwMakeContextCurrent(m_window);

    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
    {
        std::cerr << "Failed to initialize GLAD" << std::endl;
        return false;
    }

    std::cout << "INIT - GLAD: SUCCESS" << std::endl;

    std::cout << "OpenGL version: " << glGetString(GL_VERSION) << std::endl;
    std::cout << "GLSL version: " << glGetString(GL_SHADING_LANGUAGE_VERSION) << std::endl;

    SetVSync(true);
    if (m_host)
    {
        EnableTestInputOverrides(true); // Only the host's input counts.
        if (!m_host->Start())
        {
            return false;
        }
    }

    // Use framebuffer size for viewport (handles Retina/HiDPI displays)
    const glm::ivec2 framebuffer = GetFramebufferSize();
    glViewport(0, 0, framebuffer.x, framebuffer.y);

    glfwSetInputMode(m_window, GLFW_STICKY_KEYS, GLFW_TRUE);
    glfwSetInputMode(m_window, GLFW_STICKY_MOUSE_BUTTONS, GLFW_TRUE);

    glfwSetKeyCallback(m_window, key_callback);
    glfwSetMouseButtonCallback(m_window, click_callback);
    glfwSetCursorPosCallback(m_window, cursorPos_callback);
    glfwSetFramebufferSizeCallback(m_window, resize_callback);
    glfwSetScrollCallback(m_window, scroll_callback);
    glfwSetCharCallback(m_window, char_callback);

    return true;
}

void WindowManager::Shutdown()
{
    if (m_isShutdown)
    {
        return;
    }

    m_isShutdown = true;

    EnableTestInputOverrides(false);

    // Clear input handlers so late unregistration during static teardown is a no-op.
    m_inputHandlers.clear();
    m_nextHandlerId = 0;

    if (m_window != nullptr)
    {
        if (m_host)
        {
            m_host->Stop();
        }
        glfwDestroyWindow(m_window);
        m_window = nullptr;
    }

    glfwTerminate();
}

void WindowManager::CloseWindow()
{
    if (m_window == nullptr)
    {
        std::cerr << "ERROR: no window to close" << std::endl;
        return;
    }
    glfwSetWindowShouldClose(m_window, GLFW_TRUE);
}

bool WindowManager::ShouldClose() const
{
    return m_window == nullptr || glfwWindowShouldClose(m_window) != 0;
}

void WindowManager::CancelClose()
{
    if (m_window != nullptr)
    {
        glfwSetWindowShouldClose(m_window, GLFW_FALSE);
    }
}

void WindowManager::PollEvents()
{
    glfwPollEvents();
    if (m_host)
    {
        m_host->Poll(*this);
    }
}

void WindowManager::SwapBuffers()
{
    if (m_host)
    {
        m_host->Present();
        return;
    }
    if (m_window != nullptr)
    {
        glfwSwapBuffers(m_window);
    }
}

void WindowManager::SetVSync(bool enabled)
{
    m_vsync = enabled;
    glfwSwapInterval(enabled ? 1 : 0);
}

namespace
{
    /// The display that shows most of a window. nullptr if there is no display.
    GLFWmonitor *FindMonitor(glm::ivec2 position, glm::ivec2 size)
    {
        int count = 0;
        GLFWmonitor **monitors = glfwGetMonitors(&count);
        GLFWmonitor *best = count > 0 ? monitors[0] : nullptr;
        int bestArea = 0;
        for (int i = 0; i < count; ++i)
        {
            const GLFWvidmode *mode = glfwGetVideoMode(monitors[i]);
            if (mode == nullptr)
            {
                continue;
            }
            glm::ivec2 corner(0);
            glfwGetMonitorPos(monitors[i], &corner.x, &corner.y);
            const glm::ivec2 end = glm::min(position + size, corner + glm::ivec2(mode->width, mode->height));
            const glm::ivec2 shared = glm::max(end - glm::max(position, corner), glm::ivec2(0));
            if (shared.x * shared.y > bestArea)
            {
                best = monitors[i];
                bestArea = shared.x * shared.y;
            }
        }
        return best;
    }
} // namespace

void WindowManager::SetFullscreen(bool enabled)
{
    if (m_window == nullptr || m_hidden || enabled == IsFullscreen())
    {
        return;
    }
    if (enabled)
    {
        glfwGetWindowPos(m_window, &m_windowedPosition.x, &m_windowedPosition.y);
        glfwGetWindowSize(m_window, &m_windowedSize.x, &m_windowedSize.y);
        GLFWmonitor *monitor = FindMonitor(m_windowedPosition, m_windowedSize);
        const GLFWvidmode *mode = monitor != nullptr ? glfwGetVideoMode(monitor) : nullptr;
        if (mode == nullptr)
        {
            return;
        }
        glfwSetWindowMonitor(m_window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
    }
    else
    {
        glfwSetWindowMonitor(m_window, nullptr, m_windowedPosition.x, m_windowedPosition.y, m_windowedSize.x,
                             m_windowedSize.y, GLFW_DONT_CARE);
    }
    SetVSync(m_vsync); // Some drivers forget it when the window changes.
}

bool WindowManager::IsFullscreen() const
{
    return m_window != nullptr && glfwGetWindowMonitor(m_window) != nullptr;
}

glm::vec2 WindowManager::GetSize() const
{
    if (m_host)
    {
        return glm::vec2(m_host->GetFramebufferSize()) / m_host->GetPixelRatio();
    }
    int width = 0;
    int height = 0;
    if (m_window != nullptr)
    {
        glfwGetWindowSize(m_window, &width, &height);
    }
    if (m_simulatedPixelRatio > 0.0f)
    {
        return glm::vec2(GetFramebufferSize()) / m_simulatedPixelRatio;
    }
    return glm::vec2(width, height);
}

float WindowManager::GetPixelRatio() const
{
    const float width = GetSize().x;
    return width > 0.0f ? static_cast<float>(GetFramebufferSize().x) / width : 1.0f;
}

glm::ivec2 WindowManager::GetFramebufferSize() const
{
    if (m_host)
    {
        return m_host->GetFramebufferSize();
    }
    int width = 0;
    int height = 0;
    if (m_window != nullptr)
    {
        glfwGetFramebufferSize(m_window, &width, &height);
    }
    return glm::ivec2(width, height);
}

std::string WindowManager::GetClipboardText() const
{
    const char *text = m_window != nullptr ? glfwGetClipboardString(m_window) : nullptr;
    return text != nullptr ? text : "";
}

void WindowManager::SetClipboardText(const std::string &text)
{
    if (m_window != nullptr)
    {
        glfwSetClipboardString(m_window, text.c_str());
    }
}

bool WindowManager::IsKeyPressed(const std::string &keyName) const
{
    if (m_testInputOverridesEnabled)
    {
        return m_testPressedKeys.find(keyName) != m_testPressedKeys.end();
    }

    auto it = reverseKeyMap.find(keyName);
    if (it == reverseKeyMap.end())
    {
        return false;
    }
    return m_window != nullptr && glfwGetKey(m_window, it->second) == GLFW_PRESS;
}

void WindowManager::EnableTestInputOverrides(bool enabled)
{
    m_testInputOverridesEnabled = enabled;
    m_testPressedKeys.clear();
    m_mouseButtons = 0;
}

void WindowManager::SetTestKeyPressed(const std::string &keyName, bool pressed)
{
    if (!m_testInputOverridesEnabled)
    {
        return;
    }

    if (pressed)
    {
        m_testPressedKeys.insert(keyName);
    }
    else
    {
        m_testPressedKeys.erase(keyName);
    }
}

size_t WindowManager::RegisterInputHandler(InputHandler handler)
{
    size_t id = m_nextHandlerId++;
    m_inputHandlers.push_back({id, handler});
    LOG_INFO("[WindowManager] Registered input handler ID {}", id);
    return id;
}

void WindowManager::UnregisterInputHandler(size_t id)
{
    auto it = std::remove_if(m_inputHandlers.begin(), m_inputHandlers.end(),
                             [id](const auto &pair)
                             { return pair.first == id; });

    if (it != m_inputHandlers.end())
    {
        m_inputHandlers.erase(it, m_inputHandlers.end());
    }
    else
    {
        // During shutdown/static teardown, IDs can be stale; avoid logging here.
    }
}

bool WindowManager::DispatchToHandlers(const InputEvent &event)
{
    for (auto it = m_inputHandlers.rbegin(); it != m_inputHandlers.rend(); ++it)
    {
        const auto &[id, handler] = *it;
        if (handler(event))
        {
            LOG_TRACE_L2("[WindowManager] Input consumed by handler ID {}", id);
            return true;
        }
    }
    return false;
}

void WindowManager::DispatchInput(const InputEvent &event)
{
    if (!DispatchToHandlers(event))
    {
        // Lua reads input from a queue of native tables.
        ScriptManager::GetInstance().AddInputEventToQueue(event);
    }
}

glm::vec2 WindowManager::FromNative(glm::vec2 native) const
{
    const glm::vec2 size = GetSize();
    int width = 0;
    int height = 0;
    glfwGetWindowSize(m_window, &width, &height);
    return width > 0 && height > 0 ? native * size / glm::vec2(width, height) : native;
}

void WindowManager::key_callback(GLFWwindow *window, int key, int scancode, int action, int mods)
{
    WindowManager &wm = GetInstance();
    if (wm.ShouldIgnorePhysicalInput())
    {
        return;
    }

    if (action == GLFW_PRESS || action == GLFW_REPEAT)
    {
        InputEvent event;
        event.type = InputTypes::Key;
        event.input = KeyName(key);
        event.mods = mods;
        event.action = action;

        LOG_TRACE_L2("[WindowManager] Key event: key={}, action={}, mods={}", KeyName(key), action, mods);
        wm.DispatchInput(event);
    }
}

void WindowManager::click_callback(GLFWwindow *window, int button, int action, int mods)
{
    WindowManager &wm = GetInstance();
    if (wm.ShouldIgnorePhysicalInput())
    {
        return;
    }

    // Get cursor position at time of click
    double xpos, ypos;
    glfwGetCursorPos(window, &xpos, &ypos);

    LOG_TRACE_L2("[WindowManager] Mouse button: button={}, action={}, pos=({}, {})", button, action, xpos, ypos);
    wm.EmitMouseButton(wm.FromNative(glm::vec2(xpos, ypos)), button, action, mods);
}

void WindowManager::EmitMouseButton(glm::vec2 position, int button, int action, int mods)
{
    // Always emit a MouseButton event (press + release) for fine-grained UI input (@mousedown/@mouseup).
    // This is handled by C++ systems (HTMLRendererMT) and is not queued to Lua by default.
    InputEvent mouseButtonEvent;
    mouseButtonEvent.type = InputTypes::MouseButton;
    mouseButtonEvent.input = glm::vec4(position, static_cast<float>(button), static_cast<float>(action));
    mouseButtonEvent.mods = mods;
    m_cursor = position;
    if (button >= 0 && button < 32)
    {
        const unsigned bit = 1u << button;
        m_mouseButtons = action == GLFW_RELEASE ? m_mouseButtons & ~bit : m_mouseButtons | bit;
    }
    DispatchToHandlers(mouseButtonEvent);

    // Only emit Click on GLFW_PRESS to avoid double-triggering on press+release.
    if (action != GLFW_PRESS)
    {
        return;
    }

    InputEvent event;
    event.type = InputTypes::Click;
    event.input = glm::vec3(position, button);
    event.mods = mods;
    event.action = action;
    DispatchInput(event);
}

void WindowManager::cursorPos_callback(GLFWwindow *window, double xpos, double ypos)
{
    WindowManager &wm = GetInstance();
    if (wm.ShouldIgnorePhysicalInput())
    {
        return;
    }

    static int cursorMoveCount = 0;
    if (cursorMoveCount++ % 10 == 0) // Log every 10th move to reduce spam
    {
        LOG_TRACE_L1("[WindowManager] Cursor moved to ({}, {})", xpos, ypos);
    }
    wm.EmitCursor(wm.FromNative(glm::vec2(xpos, ypos)));
}

void WindowManager::EmitCursor(glm::vec2 position)
{
    m_cursor = position;
    InputEvent event;
    event.type = InputTypes::Cursor;
    event.input = position;
    DispatchInput(event);
}

void WindowManager::SendTestMouseButton(glm::vec2 position, bool pressed, int button, int mods)
{
    EmitMouseButton(position, button, pressed ? GLFW_PRESS : GLFW_RELEASE, mods);
}

void WindowManager::SendTestKey(const std::string &keyName, int mods, int action)
{
    InputEvent event;
    event.type = InputTypes::Key;
    event.input = keyName;
    event.mods = mods;
    event.action = action;
    DispatchInput(event);
}

void WindowManager::SendTestText(const std::string &text)
{
    InputEvent event;
    event.type = InputTypes::Char;
    event.input = text;
    DispatchInput(event);
}

void WindowManager::resize_callback(GLFWwindow *window, int fbWidth, int fbHeight)
{
    WindowManager &wm = GetInstance();
    if (!wm.m_host) // The hidden window's size means nothing to a host.
    {
        wm.SendResize({fbWidth, fbHeight});
    }
}

void WindowManager::SendResize(glm::ivec2 framebuffer)
{
    // Update OpenGL viewport to match new framebuffer size
    glViewport(0, 0, framebuffer.x, framebuffer.y);

    // Broadcast a Resize event to every C++ handler (HTMLRendererMT, editor
    // viewport sizing, Game's camera). The window's user pointer is not read
    // here: the editor and the splash window never set it to a Game.
    InputEvent event;
    event.type = InputTypes::Resize;
    event.input = glm::vec2(framebuffer);

    for (auto it = m_inputHandlers.rbegin(); it != m_inputHandlers.rend(); ++it)
    {
        const auto &[id, handler] = *it;
        (void)id;
        handler(event);
    }
}

void WindowManager::scroll_callback(GLFWwindow *window, double xoffset, double yoffset)
{
    WindowManager &wm = GetInstance();
    if (wm.ShouldIgnorePhysicalInput())
    {
        return;
    }

    wm.EmitScroll(glm::vec2(xoffset, yoffset));
}

void WindowManager::EmitScroll(glm::vec2 offset)
{
    InputEvent event;
    event.type = InputTypes::Scroll;
    event.input = offset;
    DispatchInput(event);
}

void WindowManager::char_callback(GLFWwindow *window, unsigned int codepoint)
{
    InputEvent event;
    event.type = InputTypes::Char;
    // Convert a Unicode codepoint to UTF-8.
    // GLFW gives us a numeric codepoint (e.g. 'A' = 65). We need a UTF-8 byte sequence
    // so InputEvent can store actual text in a std::string. The OS/UI will interpret
    // those bytes as a readable character when rendering or processing the text.
    char utf8[5] = {0};
    int len = 0;
    if (codepoint < 0x80)
    {
        // 1-byte UTF-8: 0xxxxxxx
        utf8[0] = static_cast<char>(codepoint);
        len = 1;
    }
    else if (codepoint < 0x800)
    {
        // 2-byte UTF-8: 110xxxxx 10xxxxxx
        utf8[0] = static_cast<char>(0xC0 | (codepoint >> 6));
        utf8[1] = static_cast<char>(0x80 | (codepoint & 0x3F));
        len = 2;
    }
    else if (codepoint < 0x10000)
    {
        // 3-byte UTF-8: 1110xxxx 10xxxxxx 10xxxxxx
        utf8[0] = static_cast<char>(0xE0 | (codepoint >> 12));
        utf8[1] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
        utf8[2] = static_cast<char>(0x80 | (codepoint & 0x3F));
        len = 3;
    }
    else
    {
        // 4-byte UTF-8: 11110xxx 10xxxxxx 10xxxxxx 10xxxxxx
        utf8[0] = static_cast<char>(0xF0 | (codepoint >> 18));
        utf8[1] = static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F));
        utf8[2] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
        utf8[3] = static_cast<char>(0x80 | (codepoint & 0x3F));
        len = 4;
    }
    event.input = std::string(utf8, len);

    GetInstance().DispatchInput(event);
}
