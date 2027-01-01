/** @file EditorHost.h The editor's view as the window of the game that plays in it. The game's side. */
#pragma once

#include "controllers/Game.h"
#include "controllers/WindowHost.h"
#include "systems/LiveValues.h"
#include "util/Logger.h"
#include "util/ViewLink.h"

#include <glad/glad.h>

#include <deque>
#include <memory>
#include <string>
#include <vector>

/**
 * @brief Draws into a picture that the editor shows, plays the input that the editor sends, and lets it pause the game
 *
 * The game runs as fast as the editor draws, because Present() waits for the editor's next frame. A pause here stops
 * everything, also the menus. That is apart from Game::Pause(), which is the game's own.
 *
 * It ends the game when the editor is gone.
 */
class EditorHost : public WindowHost
{
public:
    /// The handles are those of ViewLink::Join().
    bool Join(int memory, int socket, std::string &error) { return m_link.Join(memory, socket, error); }

    bool Start() override;
    void Stop() override;
    glm::ivec2 GetFramebufferSize() const override { return m_size; }
    float GetPixelRatio() const override { return m_ratio; }
    void Poll(WindowManager &window) override;
    void Present() override;

    /// For Game::SetFrameControl(). Waits a moment while there is nothing to do.
    FrameCommand NextFrame();

    /// Tells the editor about the errors that are logged, each once. For Logger::AddSink().
    std::shared_ptr<quill::Sink> MakeErrorSink();

private:
    void Receive();
    void ResizePicture();
    void Play(WindowManager &window, const ViewMessage &message);
    /// Tells the editor what changed in the object it watches.
    void Report();

    ViewLink m_link;
    glm::ivec2 m_size{1};
    float m_ratio = 1.0f;
    GLuint m_framebuffer = 0;
    GLuint m_color = 0;
    GLuint m_depth = 0;

    std::deque<ViewMessage> m_input; ///< Not played yet
    bool m_roomForNext = false;      ///< The editor has asked for another picture
    bool m_resized = false;          ///< The window's size is new to the game
    bool m_closed = false;
    bool m_paused = false;
    bool m_redraw = false; ///< The picture is out of date while paused
    int m_ticks = 0;       ///< Still to go while paused
    bool m_ticking = false;

    std::string m_watched;       ///< Object whose values the editor shows, or empty
    int m_watch = 0;             ///< The editor's number for it
    LiveValues::List m_reported; ///< What the editor knows
    bool m_reportedGone = false;
    bool m_reportNow = false;
    int m_untilReport = 0;       ///< Pictures
    std::vector<std::string> m_changes; ///< Values to set before the next tick, as in ViewMessage
};
