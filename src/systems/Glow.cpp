/** @file Glow.cpp Bright parts, blurs of growing width, and the final mix. */

#include "systems/Glow.h"
#include "util/Logger.h"
#include "util/PathResolver.h"
#include "util/Shader.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <iterator>

namespace
{
    constexpr int kMaxLevels = 8;

    /// Turns off what would disturb a full-screen pass, and puts everything back at the end of the scope.
    class FullScreenState
    {
    public:
        FullScreenState()
        {
            for (size_t i = 0; i < std::size(kCapabilities); ++i)
            {
                m_enabled[i] = glIsEnabled(kCapabilities[i]);
                glDisable(kCapabilities[i]);
            }
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_drawFramebuffer);
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &m_readFramebuffer);
            glGetIntegerv(GL_VIEWPORT, m_viewport);
            glGetIntegerv(GL_CURRENT_PROGRAM, &m_program);
            glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &m_vao);
            glGetIntegerv(GL_BLEND_SRC_RGB, &m_blend[0]);
            glGetIntegerv(GL_BLEND_DST_RGB, &m_blend[1]);
            glGetIntegerv(GL_BLEND_SRC_ALPHA, &m_blend[2]);
            glGetIntegerv(GL_BLEND_DST_ALPHA, &m_blend[3]);
            glGetIntegerv(GL_ACTIVE_TEXTURE, &m_activeTexture);
            glActiveTexture(GL_TEXTURE0);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &m_texture0);
            glActiveTexture(GL_TEXTURE1);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &m_texture1);
        }

        ~FullScreenState()
        {
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(m_texture1));
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(m_texture0));
            glActiveTexture(static_cast<GLenum>(m_activeTexture));
            glBlendFuncSeparate(m_blend[0], m_blend[1], m_blend[2], m_blend[3]);
            glBindVertexArray(static_cast<GLuint>(m_vao));
            glUseProgram(static_cast<GLuint>(m_program));
            glViewport(m_viewport[0], m_viewport[1], m_viewport[2], m_viewport[3]);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(m_drawFramebuffer));
            glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(m_readFramebuffer));
            for (size_t i = 0; i < std::size(kCapabilities); ++i)
            {
                m_enabled[i] ? glEnable(kCapabilities[i]) : glDisable(kCapabilities[i]);
            }
        }

        FullScreenState(const FullScreenState &) = delete;
        FullScreenState &operator=(const FullScreenState &) = delete;

        GLuint DrawFramebuffer() const { return static_cast<GLuint>(m_drawFramebuffer); }

    private:
        static constexpr GLenum kCapabilities[] = {GL_BLEND, GL_DEPTH_TEST, GL_SCISSOR_TEST, GL_CULL_FACE};
        GLboolean m_enabled[std::size(kCapabilities)];
        GLint m_drawFramebuffer;
        GLint m_readFramebuffer;
        GLint m_viewport[4];
        GLint m_program;
        GLint m_vao;
        GLint m_blend[4];
        GLint m_activeTexture;
        GLint m_texture0;
        GLint m_texture1;
    };

    void BindPicture(GLenum unit, GLuint texture)
    {
        glActiveTexture(unit);
        glBindTexture(GL_TEXTURE_2D, texture);
    }

    void DrawFullScreen()
    {
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
}

Glow::Glow() = default;
Glow::~Glow() = default;

Glow::Spread Glow::SpreadFor(int width, int height, float size)
{
    // Pixels of the picture that one pixel of the smallest blur covers: 2 at level 1, 4 at level 2, and so on.
    // A blur reaches about three of its own pixels.
    const float pixel = std::max(size * static_cast<float>(height) / 3.0f, 2.0f);
    // Below two pixels a side there is nothing left to blur.
    const float most = std::floor(std::log2(static_cast<float>(std::max(std::min(width, height), 4)))) - 1.0f;
    const float exact = std::min({std::log2(pixel), most, static_cast<float>(kMaxLevels)});

    Spread spread;
    spread.levels = static_cast<int>(std::ceil(exact));
    spread.lastWeight = 1.0f - (static_cast<float>(spread.levels) - exact);
    return spread;
}

bool Glow::Draw(GLuint picture, int x, int y, int width, int height, const GlowSettings &settings)
{
    if (m_unavailable || width <= 0 || height <= 0)
    {
        return false;
    }

    const FullScreenState previous;
    const Spread spread = SpreadFor(width, height, settings.size);
    if (!LoadShaders() || !Resize(width, height, spread.levels))
    {
        m_unavailable = true;
        ReleaseLevels();
        return false;
    }

    glBindVertexArray(m_emptyVao);
    DrawLevels(picture, settings, spread);

    glBindFramebuffer(GL_FRAMEBUFFER, previous.DrawFramebuffer());
    glViewport(x, y, width, height);
    // Every blur counts the same, so the sum is divided by how many went in.
    const float blurs = static_cast<float>(spread.levels - 1) + spread.lastWeight;
    m_mix->Use();
    m_mix->SetInt("picture", 0);
    m_mix->SetInt("glow", 1);
    m_mix->SetFloat("strength", settings.strength / blurs);
    BindPicture(GL_TEXTURE1, m_levels[0].texture);
    BindPicture(GL_TEXTURE0, picture);
    DrawFullScreen();
    return true;
}

void Glow::DrawLevels(GLuint picture, const GlowSettings &settings, const Spread &spread)
{
    const auto drawInto = [](const Level &level)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, level.framebuffer);
        glViewport(0, 0, level.width, level.height);
        DrawFullScreen();
    };

    m_bright->Use();
    m_bright->SetInt("picture", 0);
    m_bright->SetFloat("threshold", settings.threshold);
    BindPicture(GL_TEXTURE0, picture);
    drawInto(m_levels[0]);

    m_shrink->Use();
    m_shrink->SetInt("source", 0);
    for (int i = 1; i < spread.levels; ++i)
    {
        BindPicture(GL_TEXTURE0, m_levels[i - 1].texture);
        drawInto(m_levels[i]);
    }

    m_grow->Use();
    m_grow->SetInt("source", 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    for (int i = spread.levels - 1; i > 0; --i)
    {
        m_grow->SetFloat("weight", i == spread.levels - 1 ? spread.lastWeight : 1.0f);
        BindPicture(GL_TEXTURE0, m_levels[i].texture);
        drawInto(m_levels[i - 1]);
    }
    glDisable(GL_BLEND);
}

bool Glow::LoadShaders()
{
    if (m_mix)
    {
        return true;
    }
    const std::string shaders = PathResolver::GetResourcePath() + "shaders/";
    try
    {
        m_bright = std::make_unique<Shader>(shaders + "GlowBright.shader");
        m_shrink = std::make_unique<Shader>(shaders + "GlowShrink.shader");
        m_grow = std::make_unique<Shader>(shaders + "GlowGrow.shader");
        m_mix = std::make_unique<Shader>(shaders + "GlowMix.shader");
    }
    catch (const std::exception &error)
    {
        LOG_ERROR("[Glow] Drawing without glow: {}", error.what());
        return false;
    }
    glGenVertexArrays(1, &m_emptyVao);
    return true;
}

bool Glow::Resize(int width, int height, int levels)
{
    if (width == m_width && height == m_height && levels <= static_cast<int>(m_levels.size()))
    {
        return true;
    }
    ReleaseLevels();
    m_width = width;
    m_height = height;

    for (int i = 0; i < levels; ++i)
    {
        // Rounded up, so an odd last row or column is kept.
        width = (width + 1) / 2;
        height = (height + 1) / 2;
        Level level;
        level.width = width;
        level.height = height;

        glGenTextures(1, &level.texture);
        glBindTexture(GL_TEXTURE_2D, level.texture);
        // Small floats, because the sum of the blurs goes above 1 and faint light needs fine steps.
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R11F_G11F_B10F, width, height, 0, GL_RGB, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        glGenFramebuffers(1, &level.framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, level.framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, level.texture, 0);
        m_levels.push_back(level);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            LOG_ERROR("[Glow] Drawing without glow: no {}x{} picture for it", width, height);
            return false;
        }
    }
    return true;
}

void Glow::ReleaseLevels()
{
    for (const Level &level : m_levels)
    {
        glDeleteFramebuffers(1, &level.framebuffer);
        glDeleteTextures(1, &level.texture);
    }
    m_levels.clear();
    m_width = m_height = 0;
}

void Glow::Shutdown()
{
    ReleaseLevels();
    m_bright.reset();
    m_shrink.reset();
    m_grow.reset();
    m_mix.reset();
    glDeleteVertexArrays(1, &m_emptyVao);
    m_emptyVao = 0;
    m_unavailable = false;
}
