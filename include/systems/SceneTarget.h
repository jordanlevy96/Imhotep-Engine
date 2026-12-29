/**
 * @file SceneTarget.h
 * @brief Offscreen picture the 3D scene is drawn into, with several samples per pixel for smooth edges
 */

#pragma once

#include "systems/Glow.h"

#include <glad/glad.h>

/**
 * @brief Draws a scene with smooth edges (multisample anti-aliasing) into a rectangle of the current framebuffer
 *
 * Only the scene pays for the extra samples; UI drawn after End() does not. The finished scene also exists as one
 * plain picture before it is copied, which is where effects on the whole picture belong. Glow is one.
 *
 * @code
 * const SceneTarget::Rect area = target.Begin({0, 0, width, height}, samples, environment.glow);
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
     * @param samples Samples per pixel, up to what the driver offers. Below 2 and without glow, the scene is drawn
     *                straight to the destination, as it is when the driver can't make the offscreen picture.
     * @param glow Light that bright parts bleed, added in End()
     * @return The rectangle to draw in until End()
     */
    Rect Begin(const Rect &destination, int samples, const GlowSettings &glow = {});

    /**
     * @brief Copy the finished scene to its destination and go back to the framebuffer bound at Begin()
     * @note Changes the scissor test only during the copy. Set the viewport again before drawing more.
     */
    void End();

    void Shutdown();

private:
    bool Resize(int width, int height, int samples);
    void Release();

    Rect m_destination;
    GlowSettings m_glowSettings;
    Glow m_glow;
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
