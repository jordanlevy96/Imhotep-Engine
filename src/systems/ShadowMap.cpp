/** @file ShadowMap.cpp Depth texture for shadows and the pass that draws it. */

#include "systems/ShadowMap.h"
#include "controllers/ResourceManager.h"
#include "util/Logger.h"

#include <algorithm>

void ShadowMap::Initialize(const std::string &shaderPath, int size)
{
    Shutdown();
    GLint maxSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
    size = std::min(size, static_cast<int>(maxSize));
    if (size <= 2 * ShadowView::MARGIN)
    {
        return;
    }

    glGenTextures(1, &m_depth);
    glBindTexture(GL_TEXTURE_2D, m_depth);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    // Compare while reading, blended over four pixels: the shader gets the share of them that the sun reaches.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    GLint previousFramebuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previousFramebuffer);
    glGenFramebuffers(1, &m_framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_depth, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const bool ready = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousFramebuffer));
    if (!ready)
    {
        LOG_WARNING("[ShadowMap] No {0}x{0} shadow map; drawing without shadows", size);
        Shutdown();
        return;
    }

    m_shader = ResourceManager::GetInstance().GetShader(shaderPath);
    m_size = size;
}

bool ShadowMap::Begin(const ShadowView &view)
{
    if (m_size == 0)
    {
        return false;
    }
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_previous.framebuffer);
    glGetIntegerv(GL_VIEWPORT, m_previous.viewport);
    m_previous.scissorTest = glIsEnabled(GL_SCISSOR_TEST);
    m_previous.depthTest = glIsEnabled(GL_DEPTH_TEST);

    glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
    glViewport(0, 0, m_size, m_size);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST);
    glClear(GL_DEPTH_BUFFER_BIT);

    // Push depths slightly away from the sun, so rounding can't make a surface shade itself. Lighting.glsl does the
    // rest where surfaces are at an angle.
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.0f, 4.0f);

    m_shader->Use();
    m_shader->SetMat4("worldToClip", view.worldToClip);
    return true;
}

void ShadowMap::Draw(const std::vector<Caster> &casters)
{
    m_items.clear();
    for (const Caster &caster : casters)
    {
        DrawItem item;
        item.mesh = caster.mesh;
        m_items.push_back(item);
    }
    m_plan.Build(m_items);
    m_sorted.clear();
    for (const std::size_t index : m_plan.Order())
    {
        m_sorted.push_back(*casters[index].world);
    }
    m_worlds.Upload(m_sorted.data(), m_sorted.size());
    for (const DrawBatch &batch : m_plan.Batches())
    {
        m_worlds.Draw(*casters[m_plan.Order()[batch.first]].mesh, batch.first, batch.count);
    }
}

void ShadowMap::End()
{
    glUseProgram(0);
    glPolygonOffset(0.0f, 0.0f);
    glDisable(GL_POLYGON_OFFSET_FILL);
    if (!m_previous.depthTest)
    {
        glDisable(GL_DEPTH_TEST);
    }
    if (m_previous.scissorTest)
    {
        glEnable(GL_SCISSOR_TEST);
    }
    const GLint *viewport = m_previous.viewport;
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_previous.framebuffer));
}

void ShadowMap::Bind(int unit) const
{
    GLint previousUnit = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previousUnit);
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, m_depth);
    glActiveTexture(static_cast<GLenum>(previousUnit));
}

void ShadowMap::Shutdown()
{
    m_shader.reset();
    m_worlds.Shutdown();
    m_size = 0;
    if (m_framebuffer != 0) // Programs that never opened a window have no OpenGL functions to call.
    {
        glDeleteFramebuffers(1, &m_framebuffer);
        glDeleteTextures(1, &m_depth);
        m_framebuffer = m_depth = 0;
    }
}
