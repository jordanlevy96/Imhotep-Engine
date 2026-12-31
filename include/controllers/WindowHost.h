/** @file WindowHost.h Something that takes the window's place: it shows the picture and has the input. */
#pragma once

#include <glm/glm.hpp>

class WindowManager;

/**
 * @brief Where a game's picture goes and its input comes from, when that is not a window of its own
 *
 * WindowManager::SetHost() puts one in place of the screen, the mouse and the keyboard. The game notices nothing: its
 * window stays hidden and only gives it OpenGL. The editor's view is one (EditorHost).
 */
class WindowHost
{
public:
    virtual ~WindowHost() = default;

    /// Runs once OpenGL is ready. Must bind the framebuffer that stands for the window's own.
    virtual bool Start() = 0;
    /// Runs while OpenGL is still there.
    virtual void Stop() = 0;

    virtual glm::ivec2 GetFramebufferSize() const = 0; ///< Pixels
    virtual float GetPixelRatio() const = 0;           ///< Pixels per window unit

    /// Hands new input to the window, through the calls for input from elsewhere.
    virtual void Poll(WindowManager &window) = 0;

    /// Shows what was drawn, and waits until there is room for the next picture. Leaves its framebuffer bound.
    virtual void Present() = 0;
};
