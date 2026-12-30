/**
 * @file SceneViewport.cpp
 * @brief SceneViewport implementation
 */

#include "editor/SceneViewport.h"
#include "systems/RenderSystem.h"
#include "systems/SkyBackgroundRenderer.h"
#include "systems/SpriteSystem.h"
#include "systems/TiledBackgroundRenderer.h"
#include "components/RenderComponent.h"
#include "components/Lighting.h"
#include "components/WorldTransform.h"
#include "util/Shader.h"
#include "util/TransformUtils.h"
#include "util/Logger.h"

#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <map>
#include <optional>

namespace
{
    /// The editor's view turns and the scene's camera doesn't, so the sky stays behind the scene while this lives.
    struct SkyInWorld
    {
        SkyInWorld() { RenderSystem::SetSkyInWorld(true); }
        ~SkyInWorld() { RenderSystem::SetSkyInWorld(false); }
    };
}

SceneViewport::~SceneViewport()
{
    Shutdown();
}

bool SceneViewport::Initialize(int width, int height, Camera *camera)
{
    if (m_initialized)
    {
        LOG_WARNING("SceneViewport already initialized");
        return true;
    }

    if (!camera)
    {
        LOG_ERROR("SceneViewport: camera pointer is null");
        return false;
    }

    LOG_INFO("Initializing SceneViewport: {}x{}", width, height);

    m_width = width;
    m_height = height;
    m_camera = camera;

    // Get Registry reference
    m_registry = &Registry::GetInstance();

    // Update camera perspective for viewport dimensions
    m_camera->SetPerspective(45.0f, static_cast<float>(width), static_cast<float>(height));
    m_camera->transform.Pos = DefaultCameraPosition;

    // Create framebuffer
    if (!CreatePickFramebuffer())
    {
        LOG_ERROR("Failed to create framebuffer");
        return false;
    }

    // Create picking shader
    if (!m_pickShader)
    {
        m_pickShader = new Shader("../res/shaders/Picking.shader");
    }

    if (!m_selectionOutline.Initialize())
    {
        LOG_WARNING("SceneViewport: selection outline unavailable");
    }

    m_screenLines.Initialize();

    m_initialized = true;
    LOG_INFO("SceneViewport initialized successfully");
    return true;
}

bool SceneViewport::CreatePickFramebuffer()
{
    // Create picking texture (RGBA8) + framebuffer
    glGenTextures(1, &m_pickTexture);
    glBindTexture(GL_TEXTURE_2D, m_pickTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, m_width, m_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenRenderbuffers(1, &m_pickDepthBuffer);
    glBindRenderbuffer(GL_RENDERBUFFER, m_pickDepthBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, m_width, m_height);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    glGenFramebuffers(1, &m_pickFramebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, m_pickFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_pickTexture, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_pickDepthBuffer);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);

    GLenum pickStatus = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (pickStatus != GL_FRAMEBUFFER_COMPLETE)
    {
        LOG_ERROR("Pick framebuffer not complete: 0x{:x}", pickStatus);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        DeleteFramebuffer();
        return false;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    return true;
}

void SceneViewport::DeleteFramebuffer()
{
    if (m_pickFramebuffer != 0)
    {
        glDeleteFramebuffers(1, &m_pickFramebuffer);
        m_pickFramebuffer = 0;
    }
    if (m_pickTexture != 0)
    {
        glDeleteTextures(1, &m_pickTexture);
        m_pickTexture = 0;
    }
    if (m_pickDepthBuffer != 0)
    {
        glDeleteRenderbuffers(1, &m_pickDepthBuffer);
        m_pickDepthBuffer = 0;
    }
}

void SceneViewport::RenderToScreen(int fbX, int fbY, int fbWidth, int fbHeight)
{
    if (!m_initialized)
    {
        LOG_ERROR("Cannot render - SceneViewport not initialized");
        return;
    }

    const SkyInWorld skyInWorld;
    RenderSystem::DrawShadows(*m_camera, TiledBackgroundRenderer::GetInstance().GetShadowGroundHeight());

    // Save scissor state before enabling
    GLboolean prevScissorEnabled = glIsEnabled(GL_SCISSOR_TEST);
    GLint prevScissorBox[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_SCISSOR_BOX, prevScissorBox);

    GLfloat prevClearColor[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClearColor);

    std::vector<SceneEffect> effects = RenderSystem::GetEnvironment().effects;
    if (m_effectsShown && *m_effectsShown < effects.size())
    {
        effects.resize(*m_effectsShown);
    }

    // Render only within the viewport rectangle.
    const SceneTarget::Rect area = m_sceneTarget.Begin({fbX, fbY, fbWidth, fbHeight}, m_samples,
                                                        effects, m_seconds);
    glEnable(GL_SCISSOR_TEST);
    glViewport(area.x, area.y, area.width, area.height);
    glScissor(area.x, area.y, area.width, area.height);

    // Clear with dark gray background (inside viewport only)
    glClearColor(0.2f, 0.2f, 0.25f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // Restore scissor state
    if (prevScissorEnabled)
    {
        glEnable(GL_SCISSOR_TEST);
        glScissor(prevScissorBox[0], prevScissorBox[1], prevScissorBox[2], prevScissorBox[3]);
    }
    else
    {
        glDisable(GL_SCISSOR_TEST);
    }

    // Restore clear color
    glClearColor(prevClearColor[0], prevClearColor[1], prevClearColor[2], prevClearColor[3]);

    // Enable depth testing for 3D rendering
    glEnable(GL_DEPTH_TEST);

    // Debug: Log entity counts
    static bool logged = false;
    if (!logged)
    {
        size_t renderCount = m_registry->GetComponentSet<RenderComponent>().Size();
        size_t lightingCount = m_registry->GetComponentSet<Lighting>().Size();
        LOG_INFO("SceneViewport rendering: {} RenderComponents, {} Lighting components", renderCount, lightingCount);
        LOG_INFO("Camera position: ({}, {}, {})", m_camera->transform.Pos.x, m_camera->transform.Pos.y, m_camera->transform.Pos.z);
        logged = true;
    }

    // Sky and ground, when a script's preview turned them on (ScriptPreview). Same order as Game::Render.
    SkyBackgroundRenderer::GetInstance().Render(m_camera, 0.0f);
    TiledBackgroundRenderer::GetInstance().Render(m_camera, 0.0f);

    // Render scene using RenderSystem
    RenderSystem::Update(m_camera, 0.0f);
    m_sceneTarget.End();
    glViewport(fbX, fbY, fbWidth, fbHeight);

    if (!m_marksShown)
    {
        return;
    }
    RenderSelectionOutline(fbX, fbY, fbWidth, fbHeight);
    m_screenLines.Draw(m_lines, glm::vec2(fbWidth, fbHeight) / m_pixelScale, m_pixelScale);
}

SceneViewport::MeshBounds SceneViewport::ComputeMeshBounds(const Mesh &mesh)
{
    // Positions are the first 3 of 6 floats per vertex (see Mesh.cpp). Recomputed each
    // frame for the selected mesh only, so reloaded meshes can never leave stale bounds.
    MeshBounds bounds;
    constexpr size_t kStride = 6;
    for (size_t i = 0; i + 2 < mesh.vertices.size(); i += kStride)
    {
        const glm::vec3 p(mesh.vertices[i], mesh.vertices[i + 1], mesh.vertices[i + 2]);
        if (!bounds.valid)
        {
            bounds.min = bounds.max = p;
            bounds.valid = true;
        }
        else
        {
            bounds.min = glm::min(bounds.min, p);
            bounds.max = glm::max(bounds.max, p);
        }
    }
    return bounds;
}

SceneViewport::Ball SceneViewport::GetEntityBall(EntityID entity) const
{
    Ball ball;
    if (!m_registry->HasComponent<WorldTransform>(entity))
    {
        return ball;
    }
    const glm::mat4 &world = m_registry->GetComponent<WorldTransform>(entity).matrix;
    ball.center = glm::vec3(world[3]);
    if (m_registry->HasComponent<Sprite>(entity))
    {
        const SpriteQuad quad = SpriteSystem::GetQuad(entity, *m_camera);
        return {quad.corner + (quad.right + quad.up) * 0.5f, glm::length(quad.right + quad.up) * 0.5f};
    }
    if (m_registry->HasComponent<RenderComponent>(entity))
    {
        const auto &mesh = m_registry->GetComponent<RenderComponent>(entity).mesh;
        if (const MeshBounds bounds = mesh ? ComputeMeshBounds(*mesh) : MeshBounds(); bounds.valid)
        {
            ball.center = glm::vec3(world * glm::vec4((bounds.min + bounds.max) / 2.0f, 1.0f));
            ball.radius = glm::length(bounds.max - bounds.min) / 2.0f * TransformUtils::calculateMaxStretch(world);
        }
    }
    return ball;
}

void SceneViewport::RenderSelectionOutline(int fbX, int fbY, int fbWidth, int fbHeight)
{
    std::vector<EntityID> outlined = m_selectedParts;
    outlined.push_back(m_selectedEntityId);
    outlined.erase(std::remove_if(outlined.begin(), outlined.end(), [&](EntityID id)
    {
        return !m_registry->HasComponent<WorldTransform>(id) ||
               !(m_registry->HasComponent<Sprite>(id) ||
                 (m_registry->HasComponent<RenderComponent>(id) && m_registry->GetComponent<RenderComponent>(id).mesh));
    }), outlined.end());
    if (outlined.empty())
    {
        return;
    }

    glm::vec3 cameraPos = m_camera->transform.Pos;
    glm::mat4 view = glm::lookAt(cameraPos, cameraPos + m_camera->front, m_camera->up);

    // Style width is in window points; scale it to framebuffer pixels (HiDPI).
    SelectionOutlineStyle style = m_selectionStyle;
    style.widthPx *= m_pixelScale;

    m_selectionOutline.Begin(fbX, fbY, fbWidth, fbHeight, view, m_camera->Projection);
    std::map<const Mesh *, MeshBounds> known; // Parts often share a mesh.
    for (const EntityID id : outlined)
    {
        if (m_registry->HasComponent<Sprite>(id))
        {
            const SpriteQuad quad = SpriteSystem::GetQuad(id, *m_camera);
            m_selectionOutline.AddShape({quad.corner, quad.corner + quad.right, quad.corner + quad.up, quad.corner + quad.right + quad.up}, [&]()
            {
                SpriteSystem::DrawShapes(*m_camera, [id](EntityID other) { return other == id ? std::optional(glm::vec4(1.0f)) : std::nullopt; });
            });
        }
        if (!m_registry->HasComponent<RenderComponent>(id))
        {
            continue;
        }
        const Mesh &mesh = *m_registry->GetComponent<RenderComponent>(id).mesh;
        const glm::mat4 &world = m_registry->GetComponent<WorldTransform>(id).matrix;
        const auto [found, isNew] = known.try_emplace(&mesh);
        if (isNew)
        {
            found->second = ComputeMeshBounds(mesh);
        }
        const MeshBounds &bounds = found->second;
        if (bounds.valid)
        {
            m_selectionOutline.AddMesh(mesh.VAO, static_cast<GLsizei>(mesh.indices.size()), world, bounds.min, bounds.max);
        }
        else
        {
            m_selectionOutline.AddMesh(mesh.VAO, static_cast<GLsizei>(mesh.indices.size()), world);
        }
    }
    m_selectionOutline.End(style);
}

void SceneViewport::Shutdown()
{
    if (!m_initialized)
    {
        return;
    }

    LOG_INFO("Shutting down SceneViewport");
    if (m_pickShader)
    {
        delete m_pickShader;
        m_pickShader = nullptr;
    }
    m_selectionOutline.Shutdown();
    m_screenLines.Shutdown();
    m_sceneTarget.Shutdown();
    DeleteFramebuffer();
    m_initialized = false;
}

void SceneViewport::Resize(int width, int height)
{
    if (width == m_width && height == m_height)
    {
        return;
    }

    LOG_DEBUG("Resizing SceneViewport: {}x{} -> {}x{}", m_width, m_height, width, height);

    m_width = width;
    m_height = height;

    m_camera->SetViewport(static_cast<float>(width), static_cast<float>(height));

    // Recreate pick framebuffer
    DeleteFramebuffer();
    CreatePickFramebuffer();
}

EntityID SceneViewport::PickEntityAt(int x, int y)
{
    if (!m_initialized || m_pickFramebuffer == 0)
    {
        return ENTITY_NULL;
    }

    if (x < 0 || y < 0 || x >= m_width || y >= m_height)
    {
        return ENTITY_NULL;
    }

    // Convert from top-left origin (UI) to bottom-left origin (OpenGL readback)
    int readY = (m_height - 1) - y;

    // Render a fresh ID pass before reading.
    RenderPickingPass();

    uint8_t pixel[4] = {0, 0, 0, 0};
    glBindFramebuffer(GL_FRAMEBUFFER, m_pickFramebuffer);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(x, readY, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel[0]);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glReadBuffer(GL_BACK);

    uint32_t id24 = static_cast<uint32_t>(pixel[0]) |
                    (static_cast<uint32_t>(pixel[1]) << 8) |
                    (static_cast<uint32_t>(pixel[2]) << 16);

    if (id24 == 0)
    {
        return ENTITY_NULL;
    }

    return static_cast<EntityID>(id24 - 1u);
}

void SceneViewport::RenderPickingPass()
{
    if (!m_initialized || m_pickFramebuffer == 0 || !m_pickShader)
    {
        return;
    }

    GLint prevDrawFbo = 0;
    GLint prevReadFbo = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevDrawFbo);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevReadFbo);

    GLint prevViewport[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_VIEWPORT, prevViewport);

    GLint prevScissorBox[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_SCISSOR_BOX, prevScissorBox);

    GLint prevPolygonMode[2] = {GL_FILL, GL_FILL};
    glGetIntegerv(GL_POLYGON_MODE, prevPolygonMode);

    GLint prevProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);

    GLint prevVao = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);

    GLboolean prevBlendEnabled = glIsEnabled(GL_BLEND);
    GLboolean prevDepthEnabled = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prevScissorEnabled = glIsEnabled(GL_SCISSOR_TEST);

    GLfloat prevClearColor[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClearColor);

    glBindFramebuffer(GL_FRAMEBUFFER, m_pickFramebuffer);
    glViewport(0, 0, m_width, m_height);

    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    m_pickShader->Use();

    glm::vec3 cameraPos = m_camera->transform.Pos;
    glm::mat4 view = glm::lookAt(cameraPos, cameraPos + m_camera->front, m_camera->up);
    m_pickShader->SetMat4("view", view);
    m_pickShader->SetMat4("projection", m_camera->Projection);

    // The +1 keeps 0 for "no entity", so that the first entity can be picked too.
    const auto colorOf = [](EntityID id) -> std::optional<glm::vec4>
    {
        if (id >= 0x00FFFFFEu)
        {
            return std::nullopt; // Out of 24-bit range for picking.
        }
        const uint32_t encoded = static_cast<uint32_t>(id) + 1u;
        return glm::vec4(encoded & 0xFF, (encoded >> 8) & 0xFF, (encoded >> 16) & 0xFF, 255.0f) / 255.0f;
    };
    for (EntityID id : m_registry->GetComponentSet<RenderComponent>().Entities())
    {
        if (!m_registry->HasComponent<WorldTransform>(id) || !m_registry->HasComponent<RenderComponent>(id))
        {
            continue;
        }

        WorldTransform &wt = m_registry->GetComponent<WorldTransform>(id);
        RenderComponent &rc = m_registry->GetComponent<RenderComponent>(id);
        if (!rc.mesh)
        {
            continue;
        }

        const auto color = colorOf(id);
        if (!color)
        {
            continue;
        }

        m_pickShader->SetMat4("model", wt.matrix);
        m_pickShader->SetVec4("idColor", *color);

        glBindVertexArray(rc.mesh->VAO);
        glDrawElements(GL_TRIANGLES, rc.mesh->indices.size(), GL_UNSIGNED_INT, 0);
        glBindVertexArray(0);
    }

    SpriteSystem::DrawShapes(*m_camera, colorOf);

    // Restore GL state (picking is invoked during input handling, outside normal render flow).
    if (prevBlendEnabled)
    {
        glEnable(GL_BLEND);
    }
    else
    {
        glDisable(GL_BLEND);
    }

    if (prevDepthEnabled)
    {
        glEnable(GL_DEPTH_TEST);
    }
    else
    {
        glDisable(GL_DEPTH_TEST);
    }

    if (prevScissorEnabled)
    {
        glEnable(GL_SCISSOR_TEST);
        glScissor(prevScissorBox[0], prevScissorBox[1], prevScissorBox[2], prevScissorBox[3]);
    }
    else
    {
        glDisable(GL_SCISSOR_TEST);
    }

    glPolygonMode(GL_FRONT, prevPolygonMode[0]);
    glPolygonMode(GL_BACK, prevPolygonMode[1]);

    glUseProgram(static_cast<GLuint>(prevProgram));
    glBindVertexArray(static_cast<GLuint>(prevVao));

    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prevDrawFbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, prevReadFbo);

    // Restore clear color
    glClearColor(prevClearColor[0], prevClearColor[1], prevClearColor[2], prevClearColor[3]);
}
