/** @file SpriteSystem.h Draws the pictures in a scene. */
#pragma once

#include "util/ResourceFolders.h"
#include "Camera.h"
#include "components/Sprite.h"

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

    /// Frees what drawing needs. Call while the OpenGL context is current.
    static void Shutdown();
};
