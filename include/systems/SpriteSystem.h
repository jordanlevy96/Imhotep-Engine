/** @file SpriteSystem.h Draws the pictures in a scene. */
#pragma once

#include "util/ResourceFolders.h"
#include "Camera.h"
#include "components/Sprite.h"
#include "components/Transform.h"
#include "systems/SpritePlan.h"

#include <functional>
#include <optional>
#include <string>

/**
 * @brief Static system that draws every entity with a Sprite, and keeps the clock their frames play by
 *
 * RenderSystem::Update calls Draw() after the 3D objects. A solid object hides the pictures behind it; among
 * themselves pictures cover each other in the order of SpritePlan. They write no depth, so soft edges blend.
 *
 * Pictures show their own colors, times the entity's Transform::Color. The scene's light doesn't change them.
 *
 * @note Main thread with a current OpenGL context only
 */
class SpriteSystem
{
public:
    /**
     * @brief Load a picture and make a component of it
     * @param resources Where the picture and the engine's own files are looked up
     * @throws std::runtime_error, in words for the user, if the picture can't be used
     */
    static Sprite Create(const ResourceFolders &resources, const SpriteSettings &settings);

    /// Moves all frames on by game time, so that they stop in a pause and speed up with the game.
    static void AdvanceClock(double seconds);
    static double GetClock();

    static void Draw(const Camera &cam);

    /**
     * @brief Draw the shapes of pictures in plain colors, as Draw() places them. Blending is the caller's.
     * @param colorOf The color for an entity, or nothing to leave it out. See-through parts of a picture stay out.
     */
    static void DrawShapes(const Camera &cam, const std::function<std::optional<glm::vec4>(EntityID)> &colorOf);

    /// Where an entity's picture is, for a camera that looks from there. Only for an entity with a Sprite.
    static SpriteQuad GetQuad(EntityID entity, const Camera &cam);

    /// Frees what drawing needs. Call while the OpenGL context is current.
    static void Shutdown();

private:
    /// Sorts, uploads and draws the pictures that colorOf has a color for, or all of them in their own colors.
    static void DrawAll(const Camera &cam, const std::function<std::optional<glm::vec4>(EntityID)> *colorOf);
};
