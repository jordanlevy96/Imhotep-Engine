/**
 * @file SceneViewport.h
 * @brief Embedded 3D scene viewport for editor
 * 
 * Renders game scene into a sub-rectangle of the main framebuffer for editor UI.
 */

#pragma once

#include "Camera.h"
#include "controllers/Registry.h"
#include "editor/ScreenLines.h"
#include "editor/SelectionOutline.h"
#include "systems/SceneTarget.h"

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <cmath>
#include <optional>
#include <utility>
#include <vector>

class Shader;
class Mesh;

/**
 * @brief Viewport that renders scene to texture for editor display
 * 
 * Renders the game scene into a specified framebuffer rectangle and supports picking.
 * 
 * **Thread safety**: Must be used on main thread (OpenGL context owner)
 */
class SceneViewport {
public:
    /// Behind and above the origin; a scene file can ask for another place with editorCamera
    static constexpr glm::vec3 DefaultCameraPosition{0.0f, 5.0f, 15.0f};

    SceneViewport() = default;
    ~SceneViewport();

    /**
     * @brief Initialize FBO and use provided camera
     * @param width Viewport width in pixels
     * @param height Viewport height in pixels
     * @param camera Pointer to camera (owned by EngineCore)
     * @return true if initialization succeeded
     */
    bool Initialize(int width, int height, Camera *camera);

    /**
     * @brief Set which entity to highlight in the viewport
     * @param entityId Entity to highlight (or ENTITY_NULL for no highlight)
     */
    void SetSelectedEntity(EntityID entityId) { m_selectedEntityId = entityId; }

    /// Entities to highlight together with the selected one: what its script shows in the editor
    void SetSelectedParts(std::vector<EntityID> parts) { m_selectedParts = std::move(parts); }

    /// Set the selection outline's color and width (width in window points)
    void SetSelectionStyle(const SelectionOutlineStyle &style) { m_selectionStyle = style; }

    /// Lines to draw over the scene from now on, such as the selected object's handles
    void SetLines(std::vector<ScreenLine> lines) { m_lines = std::move(lines); }

    /// Whether to draw the selection's outline and the lines
    void SetMarksShown(bool shown) { m_marksShown = shown; }

    /// Samples per pixel for smooth edges, 0 for none (Config::AntiAliasing)
    void SetAntiAliasing(int samples) { m_samples = samples; }

    /// Framebuffer pixels per window point (2 on most HiDPI displays)
    void SetPixelScale(float scale) { m_pixelScale = scale > 0.0f ? scale : 1.0f; }

    /// Moves the time that screen effects see
    void AdvanceTime(double seconds) { m_seconds = static_cast<float>(std::fmod(m_seconds + seconds, 3600.0)); }

    /// Draws only the first of the scene's screen effects, to see what each one adds. None: all of them.
    void SetEffectsShown(std::optional<size_t> count) { m_effectsShown = count; }

    /// The scene's screen effects, for why one can't be drawn
    ScreenEffects &GetEffects() { return m_sceneTarget.GetEffects(); }

    /**
     * @brief Render scene to the default framebuffer within a rectangle
     * @param fbX Framebuffer X (origin bottom-left)
     * @param fbY Framebuffer Y (origin bottom-left)
     * @param fbWidth Width in pixels
     * @param fbHeight Height in pixels
     */
    void RenderToScreen(int fbX, int fbY, int fbWidth, int fbHeight);

    /**
     * @brief Shutdown and cleanup OpenGL resources
     */
    void Shutdown();

    /**
     * @brief Get camera reference
     * @return Reference to camera used for viewport rendering
     */
    Camera& GetCamera() { return *m_camera; }

    /**
     * @brief Resize viewport (recreates FBO)
     * @param width New width in pixels
     * @param height New height in pixels
     */
    void Resize(int width, int height);

    /**
     * @brief Get viewport width
     */
    int GetWidth() const { return m_width; }

    /**
     * @brief Get viewport height
     */
    int GetHeight() const { return m_height; }

    /**
     * @brief Pick an entity at viewport pixel coordinates
     * @param x X coordinate in viewport pixels (0..width-1), origin top-left
     * @param y Y coordinate in viewport pixels (0..height-1), origin top-left
     * @return EntityID if found, otherwise ENTITY_NULL
     * @note Uses an offscreen ID render pass into a pick buffer
     */
    EntityID PickEntityAt(int x, int y);

    /// A ball around an entity's mesh in the world, or a small one where an entity without a mesh is
    struct Ball
    {
        glm::vec3 center{0.0f};
        float radius = 1.0f;
    };
    Ball GetEntityBall(EntityID entity) const;

private:
    /**
     * @brief Create picking framebuffer (ID render pass)
     */
    bool CreatePickFramebuffer();

    /**
     * @brief Delete framebuffer resources
     */
    void DeleteFramebuffer();

    /**
     * @brief Render picking pass into pick framebuffer
     * @note Must be called on main thread with OpenGL context current
     */
    void RenderPickingPass();

    /**
     * @brief Outline the selected entity (no-op when nothing is selected)
     * @param fbX,fbY,fbWidth,fbHeight Viewport rectangle in framebuffer pixels
     */
    void RenderSelectionOutline(int fbX, int fbY, int fbWidth, int fbHeight);

    /// Local-space bounds of a mesh's positions
    struct MeshBounds
    {
        glm::vec3 min{0.0f};
        glm::vec3 max{0.0f};
        bool valid = false;
    };

    /// Bounds of a mesh's vertex positions
    static MeshBounds ComputeMeshBounds(const Mesh &mesh);

    int m_width = 0;
    int m_height = 0;
    bool m_initialized = false;

    SceneTarget m_sceneTarget;
    int m_samples = 0;
    float m_seconds = 0.0f;
    std::optional<size_t> m_effectsShown;
    bool m_marksShown = true;

    // Picking resources
    GLuint m_pickFramebuffer = 0;   ///< Offscreen framebuffer for ID rendering
    GLuint m_pickTexture = 0;       ///< Color attachment storing encoded EntityID
    GLuint m_pickDepthBuffer = 0;   ///< Depth for picking pass
    Shader *m_pickShader = nullptr; ///< Flat shader used to render IDs

    // Camera reference (owned by EngineCore)
    Camera *m_camera = nullptr;

    // Registry reference (shared with game)
    Registry* m_registry = nullptr;

    // Selection state
    EntityID m_selectedEntityId = ENTITY_NULL;  ///< Entity to highlight in viewport
    std::vector<EntityID> m_selectedParts;      ///< Outlined with it
    SelectionOutline m_selectionOutline;        ///< Draws the selected entity's outline
    SelectionOutlineStyle m_selectionStyle;     ///< Outline color and width (window points)
    ScreenLines m_screenLines;
    std::vector<ScreenLine> m_lines;
    float m_pixelScale = 1.0f;                  ///< Framebuffer pixels per window point
};
