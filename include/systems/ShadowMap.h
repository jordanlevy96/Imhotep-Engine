/**
 * @file ShadowMap.h
 * @brief Depth picture of the scene as the sun sees it, read by the lit shaders to find what is in shadow
 */

#pragma once

#include "systems/ShadowView.h"

#include <glad/glad.h>

#include <memory>
#include <string>

class Mesh;
class Shader;

/**
 * @brief Draws objects into a square depth texture and hands it to shaders
 *
 * @code
 * if (map.Begin(view))
 * {
 *     map.Draw(mesh, worldMatrix); // for each caster
 *     map.End();
 * }
 * map.Bind(shadowTextureUnit); // then draw the scene with a sampler2DShadow on that unit
 * @endcode
 *
 * @note Main thread with a current OpenGL context only. Call Shutdown() before the context goes away.
 */
class ShadowMap
{
public:
    /**
     * @param shaderPath ShadowDepth.shader
     * @param size Width and height in pixels, up to what the driver offers
     */
    void Initialize(const std::string &shaderPath, int size);

    /// Width and height in pixels, 0 before Initialize() or when the driver can't make the map
    int GetSize() const { return m_size; }

    /**
     * @brief Clear the map and send drawing to it
     * @return False when there is no map; then don't draw or call End()
     */
    bool Begin(const ShadowView &view);

    void Draw(const Mesh &mesh, const glm::mat4 &world);

    /// Go back to the framebuffer, viewport and tests in use at Begin()
    void End();

    /// Put the map on a texture unit (0, 1, ...) for reading
    void Bind(int unit) const;

    void Shutdown();

private:
    std::shared_ptr<Shader> m_shader;
    GLint m_worldUniform = -1;
    int m_size = 0;
    GLuint m_depth = 0;
    GLuint m_framebuffer = 0;

    struct
    {
        GLint framebuffer = 0;
        GLint viewport[4] = {};
        GLboolean scissorTest = GL_FALSE;
        GLboolean depthTest = GL_FALSE;
    } m_previous;
};
