/** @file GameView.h The game that plays in the editor: its picture, its input and its clock. The editor's side. */
#pragma once

#include "systems/LiveValues.h"
#include "util/InputEvent.h"
#include "util/ViewLink.h"

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>

/**
 * @brief Shows what a game draws, and gives it the mouse and the keyboard
 *
 * PlaySession starts the game with GetLink(). EditorHost is the game's side. The game has the size that its window would
 * have, and the picture is scaled to fit, so it looks as it does for a player.
 *
 * @note Main thread with a current OpenGL context only
 */
class GameView
{
public:
    /// Framebuffer pixels, from the top left
    struct Rect
    {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
    };

    GameView() = default;
    ~GameView() { m_link.Close(); }
    GameView(const GameView &) = delete;
    GameView &operator=(const GameView &) = delete;

    /// @param window The game's window, in window units
    bool Open(const glm::vec2 &window, float pixelRatio, std::string &error);
    void Close();
    bool IsOpen() const { return m_open; }
    const ViewLink &GetLink() const { return m_link; }
    /// After the game's process has started, so that the link knows when it ends
    void OnStarted() { m_link.CloseOtherEnd(); }

    /**
     * @brief Runs every frame: reads what the game says, and asks it for the next picture
     * @param isKeyDown Tells when a key that the game has is up again, by WindowManager::KeyName()
     */
    void Update(float pixelRatio, const std::function<bool(const std::string &)> &isKeyDown);

    bool HasPicture() const { return m_picture.x > 0; }
    /// The largest rectangle with the shape of the game's window in the middle of another one
    Rect Fit(const Rect &area) const;
    /// Draws the picture there, with a dark edge around it where the shape differs.
    void Draw(const Rect &area, int framebufferHeight);

    // --- Input ---
    /// Whether the game has the keyboard. Taking it away lets go of every key.
    void SetFocused(bool focused);
    bool IsFocused() const { return m_focused; }
    /// Gives an event to the game. @p at is the mouse's place in Fit(), from 0 to 1, or outside of that.
    void Send(const InputEvent &event, const glm::vec2 &at);
    /// The game has a mouse button that went down in its picture and is still held.
    bool HoldsMouse() const { return !m_buttons.empty(); }

    // --- The clock ---
    void SetPaused(bool paused);
    bool IsPaused() const { return m_paused; }
    void Tick(); ///< Goes on for one tick, and pauses first if it has to

    // --- An object's values ---
    /// Gets the values of this object from now on, or of none. Cheap when it is the one already.
    void Watch(const std::string &object);
    /// What the game said last. Empty until it answers.
    const LiveValues::List &GetValues() const { return m_values; }
    /// The game has no object of that name.
    bool IsGone() const { return m_gone; }
    /// Changes a value of the object in the game. GetValues() has it at once, and the game corrects that if it refuses.
    void SetValue(const std::string &key, const std::string &text);
    /// The values that were changed here, as they were before. They are the object's own again after Close().
    const std::map<std::string, std::string> &GetChanged() const;
    /// Puts a changed value back.
    void ResetValue(const std::string &key);
    /// Whether the values are others than at the last call
    bool TakeNews() { return std::exchange(m_news, false); }

    /// The errors that the game has logged, each once
    int GetErrorCount() const { return m_errors; }
    const std::string &GetFirstError() const { return m_firstError; } ///< Others often follow from it.

private:
    void SendSize();

    ViewLink m_link;
    bool m_open = false;
    glm::vec2 m_window{1.0f};
    float m_ratio = 1.0f;
    bool m_focused = false;
    bool m_paused = false;
    std::set<std::string> m_keys; ///< Down in the game
    std::set<int> m_buttons;
    glm::vec2 m_mouse{0.0f}; ///< In the game's window
    std::string m_watched;
    int m_watch = 0; ///< Counts up with each one, so that late words about another object don't count
    LiveValues::List m_values;
    bool m_gone = false;
    bool m_news = false;
    std::map<std::string, std::map<std::string, std::string>> m_changed; ///< For each object: GetChanged()

    int m_errors = 0;
    std::string m_firstError;

    glm::ivec2 m_picture{0}; ///< Size of what m_texture holds
    GLuint m_texture = 0;
    GLuint m_framebuffer = 0;
};
