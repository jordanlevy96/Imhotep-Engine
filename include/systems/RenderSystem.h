/**
 * @file RenderSystem.h
 * @brief ECS system for 3D scene rendering with lighting support
 */

#pragma once

#include "Camera.h"
#include "components/RenderComponent.h"
#include "components/Tween.h"
#include "systems/SceneEnvironment.h"
#include "systems/SkySun.h"

#include <optional>
#include <string>

/**
 * @brief Static system for rendering 3D entities with meshes, shaders, and lighting
 *
 * Iterates through entities with RenderComponent and renders them using OpenGL.
 * Supports hierarchical transformations (parent/child relationships) and lighting.
 *
 * **Rendering Pipeline:**
 * 1. DrawShadows(): draw what the sun reaches into the shadow map
 * 2. Update(): sort the entities with a RenderComponent into batches (DrawPlan)
 * 3. Send what is the same for every object as uniforms: camera, environment, shadows
 * 4. Draw each batch in one call, with each object's place, color and light from a buffer (InstanceBuffer)
 * 5. Draw the pictures in the scene (SpriteSystem)
 *
 * **Performance:**
 * - Objects with the same mesh and shader share a draw call, whatever their color or light
 * - See-through objects are drawn after the solid ones, in the order they were made, and share a call only with their
 *   neighbors in that order
 * - An object with uniforms of its own (RenderComponent::AddUniform) takes a call of its own
 *
 * @note All methods are static. The only state is the current scene's environment and the shadow map.
 * @note Rendering occurs on main thread with active OpenGL context
 */
class RenderSystem
{
public:
    /// What the last SetEnvironment() set
    static const SceneEnvironment &GetEnvironment();

    /**
     * @brief Render all entities with RenderComponent or Lighting components
     * @param cam Camera providing view and projection matrices
     * @param delta Time since last frame in seconds (currently unused)
     * @note Must be called from main thread with OpenGL context active
     */
    static void Update(Camera *cam, float delta);

    /**
     * @brief Why an object's shader can't show it, in words for the user, or empty if nothing is known to be wrong
     *
     * Finds shaders that still read their object's place or color as uniforms, which nothing sets.
     * Update() logs it once per shader file and draws the object in pink (InitializeBrokenShader()).
     */
    static std::string FindShaderProblem(const RenderComponent &object);

    /**
     * @brief Load the pink shader that stands in for shaders with a problem. Without this call their objects are invisible.
     * @param resourcePath Folder holding shaders/, ending in '/'
     */
    static void InitializeBrokenShader(const std::string &resourcePath);

    /**
     * @brief Make the sun's shadow map. Without this call, or with size 0, nothing casts a shadow.
     * @param resourcePath Folder holding shaders/, ending in '/'
     * @param mapSize Width and height of the map in pixels (Config::ShadowMapSize)
     */
    static void InitializeShadows(const std::string &resourcePath, int mapSize);

    /**
     * @brief Draw the shadows that the next Update() with this camera shows
     *
     * Solid objects with a lit shader cast shadows. See-through ones and unlit ones, such as light markers, don't.
     *
     * @param groundHeight Height of a flat ground that also shows shadows but isn't an entity, if there is one
     * @note Call it before starting on the picture itself (SceneTarget::Begin): graphics cards that draw in tiles, like
     *       Apple's, are slow to leave a half-drawn picture and come back to it.
     */
    static void DrawShadows(const Camera &cam, std::optional<float> groundHeight = std::nullopt);

    /**
     * @brief Let a shader that includes SunShadow.glsl read this frame's shadows
     * @param shader Shader in use, drawn between DrawShadows() and the end of Update()
     */
    static void SetShadowUniforms(const Shader &shader);

    /**
     * @brief Free the shadow map
     * @note Call while the OpenGL context is current. Does nothing if there is no map.
     */
    static void Shutdown();

    /**
     * @brief Set the sun, ambient light and exposure for every lit object, until the next call
     * @note Scene loading calls this with the scene file's `environment` block
     */
    static void SetEnvironment(const SceneEnvironment &environment);

    /**
     * @brief Say where the sky's sun is, or that it has none
     *
     * Scripts call this through the Lua table SkySun. The light uses it if the environment's sunFollowsSky is on.
     */
    static void SetSkySun(const std::optional<SkySun> &sun);

    /// What the last SetSkySun() set
    static const std::optional<SkySun> &GetSkySun();

    /**
     * @brief Hold the sky still in the world, instead of on the screen
     *
     * The sky is then what a camera that looks along -Z has behind its scene, and other cameras turn away from it. The
     * editor uses it, because its view turns while the scene's camera doesn't. Off by default.
     */
    static void SetSkyInWorld(bool inWorld);
    static bool IsSkyInWorld();

    /// The way the sun's light travels in a picture taken with this camera
    static glm::vec3 GetSunDirection(const Camera &cam);

private:
    /**
     * @brief Draw every entity with a RenderComponent, alike ones together
     */
    static void DrawObjects(const Camera &cam);

    /**
     * @brief Send what is the same for every object (camera, environment, shadows) to a shader in use
     */
    static void SetFrameUniforms(const Shader &shader, const Camera &cam);

    /**
     * @brief Apply uniform values to active shader program
     * @param uniforms Map of uniform names to values
     * @param shader Shader program to set uniforms on
     * @note Currently unused - uniforms set via Shader::SetUniforms()
     */
    static void SetUniforms(std::unordered_map<UniformWrapper, Uniform> uniforms, Shader *shader);
};