/**
 * @file FullScreenPass.h
 * @brief Saves OpenGL state around passes that draw over a whole picture
 */

#pragma once

#include <glad/glad.h>

#include <cstddef>
#include <iterator>

/**
 * @brief Turns off what would disturb full-screen passes, and puts everything back at the end of the scope
 *
 * Covers what such passes change: framebuffers, viewport, program, vertex array, blending, and texture units 0 and 1.
 * @note Main thread with a current OpenGL context only
 */
class FullScreenPass
{
public:
    FullScreenPass()
    {
        for (std::size_t i = 0; i < std::size(kCapabilities); ++i)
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

    ~FullScreenPass()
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
        for (std::size_t i = 0; i < std::size(kCapabilities); ++i)
        {
            m_enabled[i] ? glEnable(kCapabilities[i]) : glDisable(kCapabilities[i]);
        }
    }

    FullScreenPass(const FullScreenPass &) = delete;
    FullScreenPass &operator=(const FullScreenPass &) = delete;

    /// One triangle over the viewport, for shaders with include/FullScreen.glsl. Needs an empty vertex array bound.
    static void Draw() { glDrawArrays(GL_TRIANGLES, 0, 3); }

    /// The framebuffer that was bound for drawing before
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
