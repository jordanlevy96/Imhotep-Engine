/**
 * @file SelectionOutline.cpp
 * @brief SelectionOutline implementation
 */

#include "editor/SelectionOutline.h"
#include "util/Shader.h"
#include "util/Logger.h"

#include <algorithm>
#include <cmath>
#include <exception>

namespace
{
    constexpr float kMaxOutlineWidthPx = 8.0f; // matches the search radius cap in SelectionOutline.shader
}

SelectionOutline::~SelectionOutline()
{
    Shutdown();
}

bool SelectionOutline::Initialize()
{
    if (m_initialized)
    {
        return true;
    }

    try
    {
        m_maskShader = new Shader("../res/shaders/SelectionMask.shader");
        m_compositeShader = new Shader("../res/shaders/SelectionOutline.shader");
    }
    catch (const std::exception &e)
    {
        LOG_ERROR("SelectionOutline: failed to load shaders: {}", e.what());
        Shutdown();
        return false;
    }

    // Core profile needs a bound VAO even for a vertex-less full-screen triangle.
    glGenVertexArrays(1, &m_emptyVao);

    m_initialized = true;
    return true;
}

void SelectionOutline::Shutdown()
{
    DeleteMask();
    if (m_emptyVao != 0)
    {
        glDeleteVertexArrays(1, &m_emptyVao);
        m_emptyVao = 0;
    }
    delete m_maskShader;
    m_maskShader = nullptr;
    delete m_compositeShader;
    m_compositeShader = nullptr;
    m_initialized = false;
    m_active = false;
}

bool SelectionOutline::EnsureMaskSize(int width, int height)
{
    if (m_maskFramebuffer != 0 && width == m_maskWidth && height == m_maskHeight)
    {
        return true;
    }

    DeleteMask();

    glGenTextures(1, &m_maskTexture);
    glBindTexture(GL_TEXTURE_2D, m_maskTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenFramebuffers(1, &m_maskFramebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, m_maskFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_maskTexture, 0);
    const GLenum drawBuffer = GL_COLOR_ATTACHMENT0;
    glDrawBuffers(1, &drawBuffer);

    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE)
    {
        LOG_ERROR("SelectionOutline: mask framebuffer not complete: 0x{:x}", status);
        DeleteMask();
        return false;
    }

    m_maskWidth = width;
    m_maskHeight = height;
    return true;
}

void SelectionOutline::DeleteMask()
{
    if (m_maskFramebuffer != 0)
    {
        glDeleteFramebuffers(1, &m_maskFramebuffer);
        m_maskFramebuffer = 0;
    }
    if (m_maskTexture != 0)
    {
        glDeleteTextures(1, &m_maskTexture);
        m_maskTexture = 0;
    }
    m_maskWidth = 0;
    m_maskHeight = 0;
}

void SelectionOutline::Begin(int fbX, int fbY, int fbWidth, int fbHeight,
                             const glm::mat4 &view, const glm::mat4 &projection)
{
    m_active = false;
    m_meshCount = 0;
    if (!m_initialized || fbWidth <= 0 || fbHeight <= 0)
    {
        return;
    }

    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_prevDrawFbo);
    glGetIntegerv(GL_VIEWPORT, m_prevViewport);

    if (!EnsureMaskSize(fbWidth, fbHeight))
    {
        return;
    }

    m_fbX = fbX;
    m_fbY = fbY;
    m_fbWidth = fbWidth;
    m_fbHeight = fbHeight;

    GLboolean prevScissor = glIsEnabled(GL_SCISSOR_TEST);
    glDisable(GL_SCISSOR_TEST);

    glBindFramebuffer(GL_FRAMEBUFFER, m_maskFramebuffer);
    glViewport(0, 0, fbWidth, fbHeight);
    GLfloat prevClear[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClear);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glClearColor(prevClear[0], prevClear[1], prevClear[2], prevClear[3]);
    if (prevScissor)
    {
        glEnable(GL_SCISSOR_TEST);
    }

    m_viewProjection = projection * view;
    m_boundsUnlimited = false;
    m_boundsEmpty = true;

    m_maskShader->Use();
    m_maskShader->SetMat4("view", view);
    m_maskShader->SetMat4("projection", projection);
    m_active = true;
}

void SelectionOutline::AddMesh(GLuint vao, GLsizei indexCount, const glm::mat4 &model,
                               const glm::vec3 &localMin, const glm::vec3 &localMax)
{
    if (!m_active || vao == 0 || indexCount <= 0)
    {
        return;
    }
    GrowBounds(model, localMin, localMax);
    const bool unlimited = m_boundsUnlimited;
    AddMesh(vao, indexCount, model);
    m_boundsUnlimited = unlimited;
}

void SelectionOutline::GrowBounds(const glm::mat4 &model, const glm::vec3 &localMin, const glm::vec3 &localMax)
{
    const glm::mat4 mvp = m_viewProjection * model;
    for (int i = 0; i < 8; ++i)
    {
        const glm::vec4 corner((i & 1) ? localMax.x : localMin.x,
                               (i & 2) ? localMax.y : localMin.y,
                               (i & 4) ? localMax.z : localMin.z, 1.0f);
        const glm::vec4 clip = mvp * corner;
        if (clip.w <= 1e-4f)
        {
            m_boundsUnlimited = true; // behind or at the camera: projected box is unreliable
            return;
        }
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        const glm::vec2 px((ndc.x * 0.5f + 0.5f) * static_cast<float>(m_fbWidth),
                           (ndc.y * 0.5f + 0.5f) * static_cast<float>(m_fbHeight));
        if (m_boundsEmpty)
        {
            m_boundsMin = m_boundsMax = px;
            m_boundsEmpty = false;
        }
        else
        {
            m_boundsMin = glm::min(m_boundsMin, px);
            m_boundsMax = glm::max(m_boundsMax, px);
        }
    }
}

void SelectionOutline::AddMesh(GLuint vao, GLsizei indexCount, const glm::mat4 &model)
{
    if (!m_active || vao == 0 || indexCount <= 0)
    {
        return;
    }
    // Without bounds the outline pass must cover the whole rectangle.
    m_boundsUnlimited = true;

    DrawIntoMask([&]()
    {
        m_maskShader->Use();
        m_maskShader->SetMat4("model", model);
        glBindVertexArray(vao);
        glDrawElements(GL_TRIANGLES, indexCount, GL_UNSIGNED_INT, 0);
        glBindVertexArray(0);
    });
}

void SelectionOutline::AddShape(const std::vector<glm::vec3> &corners, const std::function<void()> &draw)
{
    if (!m_active)
    {
        return;
    }
    for (const glm::vec3 &corner : corners)
    {
        GrowBounds(glm::mat4(1.0f), corner, corner);
    }
    DrawIntoMask(draw);
}

void SelectionOutline::DrawIntoMask(const std::function<void()> &draw)
{
    // The silhouette ignores depth so the full outline shows even when partly hidden.
    GLboolean prevDepth = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prevBlend = glIsEnabled(GL_BLEND);
    GLboolean prevCull = glIsEnabled(GL_CULL_FACE);
    GLint prevPolygonMode[2] = {GL_FILL, GL_FILL};
    glGetIntegerv(GL_POLYGON_MODE, prevPolygonMode);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    glBindFramebuffer(GL_FRAMEBUFFER, m_maskFramebuffer);
    glViewport(0, 0, m_fbWidth, m_fbHeight);
    draw();
    ++m_meshCount;

    if (prevDepth)
        glEnable(GL_DEPTH_TEST);
    if (prevBlend)
        glEnable(GL_BLEND);
    if (prevCull)
        glEnable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, static_cast<GLenum>(prevPolygonMode[0]));
}

void SelectionOutline::End(const SelectionOutlineStyle &style)
{
    if (!m_active)
    {
        return;
    }
    m_active = false;

    // Back to the caller's framebuffer and viewport.
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_prevDrawFbo));
    glViewport(m_prevViewport[0], m_prevViewport[1], m_prevViewport[2], m_prevViewport[3]);

    if (m_meshCount == 0)
    {
        glUseProgram(0);
        return;
    }

    GLboolean prevDepth = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prevBlend = glIsEnabled(GL_BLEND);
    GLboolean prevScissor = glIsEnabled(GL_SCISSOR_TEST);
    GLint prevScissorBox[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_SCISSOR_BOX, prevScissorBox);
    GLint prevBlendSrc = GL_ONE, prevBlendDst = GL_ZERO;
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &prevBlendSrc);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &prevBlendDst);

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    // Shade only pixels that can be within the outline width of a mesh.
    const float width = std::clamp(style.widthPx, 0.0f, kMaxOutlineWidthPx);
    int sx = 0, sy = 0, sw = m_fbWidth, sh = m_fbHeight;
    if (!m_boundsUnlimited && !m_boundsEmpty)
    {
        const float pad = std::ceil(width) + 2.0f;
        const int x0 = std::max(0, static_cast<int>(std::floor(m_boundsMin.x - pad)));
        const int y0 = std::max(0, static_cast<int>(std::floor(m_boundsMin.y - pad)));
        const int x1 = std::min(m_fbWidth, static_cast<int>(std::ceil(m_boundsMax.x + pad)));
        const int y1 = std::min(m_fbHeight, static_cast<int>(std::ceil(m_boundsMax.y + pad)));
        sx = x0;
        sy = y0;
        sw = std::max(0, x1 - x0);
        sh = std::max(0, y1 - y0);
    }

    glEnable(GL_SCISSOR_TEST);
    glScissor(m_fbX + sx, m_fbY + sy, sw, sh);
    glViewport(m_fbX, m_fbY, m_fbWidth, m_fbHeight);

    m_compositeShader->Use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_maskTexture);
    m_compositeShader->SetInt("mask", 0);
    m_compositeShader->SetVec2("rectOrigin", static_cast<float>(m_fbX), static_cast<float>(m_fbY));
    m_compositeShader->SetVec4("outlineColor", style.color);
    m_compositeShader->SetFloat("outlineWidth", width);
    m_compositeShader->SetFloat("fillAlpha", std::clamp(style.fillAlpha, 0.0f, 1.0f));

    glBindVertexArray(m_emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);

    // Restore state
    glViewport(m_prevViewport[0], m_prevViewport[1], m_prevViewport[2], m_prevViewport[3]);
    glBlendFunc(static_cast<GLenum>(prevBlendSrc), static_cast<GLenum>(prevBlendDst));
    if (prevDepth)
        glEnable(GL_DEPTH_TEST);
    if (!prevBlend)
        glDisable(GL_BLEND);
    glScissor(prevScissorBox[0], prevScissorBox[1], prevScissorBox[2], prevScissorBox[3]);
    if (!prevScissor)
        glDisable(GL_SCISSOR_TEST);
}
