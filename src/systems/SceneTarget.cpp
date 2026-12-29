/** @file SceneTarget.cpp Offscreen multisampled scene picture and its copy to the window. */

#include "systems/SceneTarget.h"
#include "util/Logger.h"

#include <algorithm>

SceneTarget::Rect SceneTarget::Begin(const Rect &destination, int samples, const std::vector<SceneEffect> &effects,
                                     float seconds)
{
    m_active = false;
    GLint maxSamples = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    samples = std::min(samples, static_cast<int>(maxSamples));
    samples = samples < 2 ? 0 : samples;

    if ((samples == 0 && !ScreenEffects::AnyOn(effects)) || destination.width <= 0 || destination.height <= 0)
    {
        return destination;
    }

    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_previousFramebuffer);
    if (!Resize(destination.width, destination.height, samples))
    {
        return destination;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, m_sampledFramebuffer);
    m_destination = destination;
    m_wanted = effects;
    m_seconds = seconds;
    m_active = true;
    return {0, 0, destination.width, destination.height};
}

void SceneTarget::End()
{
    if (!m_active)
    {
        return;
    }
    m_active = false;

    const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    glDisable(GL_SCISSOR_TEST);

    // Two copies: averaging samples needs equal pixel formats, and the window's format is not ours to choose.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_sampledFramebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_framebuffer);
    glBlitFramebuffer(0, 0, m_width, m_height, 0, 0, m_width, m_height, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    const Rect &to = m_destination;
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_previousFramebuffer));
    if (!m_effects.Draw(m_color, to.x, to.y, to.width, to.height, m_wanted, m_seconds))
    {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_framebuffer);
        glBlitFramebuffer(0, 0, m_width, m_height, to.x, to.y, to.x + to.width, to.y + to.height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(m_previousFramebuffer));
    }
    if (scissor)
    {
        glEnable(GL_SCISSOR_TEST);
    }
}

void SceneTarget::Shutdown()
{
    Release();
    m_effects.Shutdown();
    m_width = m_height = m_samples = 0;
    m_unavailable = false;
}

bool SceneTarget::Resize(int width, int height, int samples)
{
    if (width == m_width && height == m_height && samples == m_samples)
    {
        return !m_unavailable;
    }
    Release();
    m_width = width;
    m_height = height;
    m_samples = samples;

    glGenRenderbuffers(1, &m_sampledColor);
    glBindRenderbuffer(GL_RENDERBUFFER, m_sampledColor);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, width, height);
    glGenRenderbuffers(1, &m_sampledDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, m_sampledDepth);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, width, height);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    glGenFramebuffers(1, &m_sampledFramebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, m_sampledFramebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_sampledColor);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_sampledDepth);
    const bool sampledReady = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

    glGenTextures(1, &m_color);
    glBindTexture(GL_TEXTURE_2D, m_color);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &m_framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_color, 0);
    const bool ready = sampledReady && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_previousFramebuffer));
    m_unavailable = !ready;
    if (!ready)
    {
        LOG_WARNING("[SceneTarget] No offscreen picture with {} samples at {}x{}; drawing without smooth edges and effects", samples, width, height);
        Release();
    }
    return ready;
}

void SceneTarget::Release()
{
    // Deleting name 0 does nothing.
    glDeleteFramebuffers(1, &m_sampledFramebuffer);
    glDeleteFramebuffers(1, &m_framebuffer);
    glDeleteRenderbuffers(1, &m_sampledColor);
    glDeleteRenderbuffers(1, &m_sampledDepth);
    glDeleteTextures(1, &m_color);
    m_sampledFramebuffer = m_framebuffer = m_sampledColor = m_sampledDepth = m_color = 0;
}
