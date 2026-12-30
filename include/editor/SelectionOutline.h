/**
 * @file SelectionOutline.h
 * @brief Screen-space outline for selected meshes in the editor viewport
 */

#pragma once

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <functional>
#include <vector>

class Shader;

/**
 * @brief Look of a selection outline
 */
struct SelectionOutlineStyle
{
    glm::vec4 color{1.0f, 0.63f, 0.16f, 1.0f}; ///< Outline color (RGBA)
    float widthPx = 3.0f;                       ///< Outline width in framebuffer pixels
    float fillAlpha = 0.0f;                     ///< Optional tint over the selected mesh (0 = none)
};

/**
 * @brief Draws a constant-width outline around one or more meshes
 *
 * Each mesh's silhouette is drawn into an offscreen mask, then a full-screen
 * pass draws the outline wherever a pixel is near the mask but outside it.
 * Works for any mesh (no normals or stencil buffer needed) and never shows
 * triangle edges or back faces.
 *
 * Usage, after the scene has been drawn into the current framebuffer:
 * @code
 * outline.Begin(fbX, fbY, fbW, fbH, view, projection);
 * outline.AddMesh(mesh->VAO, indexCount, model);  // once per selected mesh
 * outline.End(style);
 * @endcode
 *
 * **Thread safety**: main thread only (OpenGL context owner). GL state touched
 * by Begin/End is restored before End returns.
 */
class SelectionOutline
{
public:
    SelectionOutline() = default;
    ~SelectionOutline();

    SelectionOutline(const SelectionOutline &) = delete;
    SelectionOutline &operator=(const SelectionOutline &) = delete;

    /**
     * @brief Load shaders and create GL objects
     * @return true on success; on failure Begin/End do nothing
     */
    bool Initialize();

    /// Release GL objects (safe to call more than once)
    void Shutdown();

    /**
     * @brief Start collecting meshes for one outline pass
     * @param fbX,fbY,fbWidth,fbHeight Target rectangle in framebuffer pixels (bottom-left origin)
     * @param view,projection Camera matrices used to draw the meshes
     */
    void Begin(int fbX, int fbY, int fbWidth, int fbHeight,
               const glm::mat4 &view, const glm::mat4 &projection);

    /**
     * @brief Add a mesh's silhouette to the current pass
     * @param vao Vertex array with positions at attribute 0
     * @param indexCount Number of GL_UNSIGNED_INT indices to draw
     * @param model World matrix
     */
    void AddMesh(GLuint vao, GLsizei indexCount, const glm::mat4 &model);

    /**
     * @brief Add a mesh with its local-space bounds, so the outline pass only
     *        shades pixels near it (the overload without bounds shades the whole rectangle)
     * @param localMin,localMax Axis-aligned bounds of the mesh's vertex positions
     */
    void AddMesh(GLuint vao, GLsizei indexCount, const glm::mat4 &model,
                 const glm::vec3 &localMin, const glm::vec3 &localMax);

    /**
     * @brief Add any shape
     * @param corners Points around the shape in the world, so that only pixels near it are shaded
     * @param draw Draws it in white, with the shader and matrices it needs
     */
    void AddShape(const std::vector<glm::vec3> &corners, const std::function<void()> &draw);

    /**
     * @brief Draw the outline into the framebuffer that was bound at Begin
     * @param style Color, width and optional fill
     */
    void End(const SelectionOutlineStyle &style);

    bool IsInitialized() const { return m_initialized; }

private:
    bool EnsureMaskSize(int width, int height);
    void GrowBounds(const glm::mat4 &model, const glm::vec3 &localMin, const glm::vec3 &localMax);
    void DrawIntoMask(const std::function<void()> &draw);
    void DeleteMask();

    bool m_initialized = false;
    bool m_active = false;

    Shader *m_maskShader = nullptr;
    Shader *m_compositeShader = nullptr;
    GLuint m_emptyVao = 0;

    GLuint m_maskFramebuffer = 0;
    GLuint m_maskTexture = 0;
    int m_maskWidth = 0;
    int m_maskHeight = 0;

    // Target rectangle and state captured at Begin
    int m_fbX = 0;
    int m_fbY = 0;
    int m_fbWidth = 0;
    int m_fbHeight = 0;
    GLint m_prevDrawFbo = 0;
    GLint m_prevViewport[4] = {0, 0, 0, 0};
    int m_meshCount = 0;

    // Screen-space bounds of the added meshes, in mask pixels
    glm::mat4 m_viewProjection{1.0f};
    bool m_boundsUnlimited = false; ///< A mesh had no bounds or crossed the camera plane
    bool m_boundsEmpty = true;
    glm::vec2 m_boundsMin{0.0f};
    glm::vec2 m_boundsMax{0.0f};
};
