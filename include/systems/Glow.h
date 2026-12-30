/**
 * @file Glow.h
 * @brief Light that bleeds from the bright parts of a finished picture, like a neon sign's: the Bloom effect of ScreenEffects
 */

#pragma once

#include "systems/GlowSettings.h"

#include <glad/glad.h>

#include <memory>
#include <vector>

class Shader;

/**
 * @brief Copies a picture into the current framebuffer and adds the glow of its bright parts
 *
 * 1. GlowBright.shader keeps the bright parts, at half the size.
 * 2. GlowShrink.shader halves that again and again. Each smaller picture is a wider blur.
 * 3. GlowGrow.shader adds the blurs up on the way back, from the smallest to the largest.
 * 4. effects/Bloom.shader adds the sum to the picture. It also lists the settings (ShaderSetting).
 *
 * It only sees colors, so everything bright glows, whatever object it belongs to.
 *
 * @note Main thread with a current OpenGL context only. Call Shutdown() before the context goes away.
 */
class Glow
{
public:
    struct Spread
    {
        int levels = 1;          ///< Blurred pictures to use, each half the size of the one before
        float lastWeight = 1.0f; ///< Share of the smallest one, so the size changes without steps
    };

    Glow();
    ~Glow();

    /// Blurs needed to reach @p size of the picture's height. The reach is a share, so it looks the same at any resolution.
    static Spread SpreadFor(int width, int height, float size);

    /**
     * @brief Draw @p picture with its glow into the rectangle @p x, @p y, @p width, @p height of the bound framebuffer
     * @param picture Texture of exactly @p width by @p height
     * @param mix effects/Bloom.shader, with any setting of its own that GlowSettings doesn't have already in it
     * @return false if the driver or the shaders can't do it; nothing is drawn then
     * @note Leaves OpenGL state as it was
     */
    bool Draw(GLuint picture, int x, int y, int width, int height, const GlowSettings &settings, Shader &mix);

    void Shutdown();

private:
    struct Level
    {
        GLuint framebuffer = 0;
        GLuint texture = 0;
        int width = 0;
        int height = 0;
    };

    bool LoadShaders();
    bool Resize(int width, int height, int levels);
    void ReleaseLevels();
    void DrawLevels(GLuint picture, const GlowSettings &settings, const Spread &spread);

    std::unique_ptr<Shader> m_bright;
    std::unique_ptr<Shader> m_shrink;
    std::unique_ptr<Shader> m_grow;
    GLuint m_emptyVao = 0; ///< Core profile needs one bound even when a draw reads no vertices
    std::vector<Level> m_levels;
    int m_width = 0;
    int m_height = 0;
    bool m_unavailable = false; ///< Failed once; don't try and log it every frame
};
