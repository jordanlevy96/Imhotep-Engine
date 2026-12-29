/**
 * @file SceneTarget.h
 * @brief Offscreen picture the 3D scene is drawn into, with several samples per pixel for smooth edges
 */

#pragma once

#include "systems/ScreenEffects.h"

#include <glad/glad.h>

#include <vector>

/**
 * @brief Draws a scene with smooth edges (multisample anti-aliasing) into a rectangle of the current framebuffer
 *
 * Only the scene pays for the extra samples; UI drawn after End() does not. The finished scene also exists as one
 * plain picture before it is copied, which is where ScreenEffects changes it.
 *
 * @code
 * const SceneTarget::Rect area = target.Begin({0, 0, width, height}, samples, environment.effects, seconds);
 * glViewport(area.x, area.y, area.width, area.height); // then clear and draw the scene
 * target.End();
 * @endcode
 *
 * @note Main thread with a current OpenGL context only. Call Shutdown() before the context goes away.
 */
class SceneTarget
{
public:
    struct Rect
    {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
    };

    /**
     * @brief Send drawing to the offscreen picture
     * @param destination Where End() puts the scene, in pixels of the framebuffer bound now
     * @param samples Samples per pixel, up to what the driver offers. Below 2 and without effects, the scene is drawn
     *                straight to the destination, as it is when the driver can't make the offscreen picture.
     * @param effects What End() does to the finished picture, in this order
     * @param seconds Time for effects that move
     * @return The rectangle to draw in until End()
     */
    Rect Begin(const Rect &destination, int samples, const std::vector<SceneEffect> &effects = {}, float seconds = 0.0f);

    /**
     * @brief Copy the finished scene to its destination and go back to the framebuffer bound at Begin()
     * @note Changes the scissor test only during the copy. Set the viewport again before drawing more.
     */
    void End();

    ScreenEffects &GetEffects() { return m_effects; }

    void Shutdown();

private:
    bool Resize(int width, int height, int samples);
    void Release();

    Rect m_destination;
    ScreenEffects m_effects;
    std::vector<SceneEffect> m_wanted; ///< Effects for End()
    float m_seconds = 0.0f;
    GLint m_previousFramebuffer = 0;
    bool m_active = false;

    // Kept between frames until the size or sample count changes.
    int m_width = 0;
    int m_height = 0;
    int m_samples = 0;
    bool m_unavailable = false;     ///< The driver refused this size and sample count
    GLuint m_sampledFramebuffer = 0;
    GLuint m_sampledColor = 0;
    GLuint m_sampledDepth = 0;
    GLuint m_framebuffer = 0;       ///< Samples averaged to one color per pixel
    GLuint m_color = 0;
};
