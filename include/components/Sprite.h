/** @file Sprite.h A picture in the scene. */
#pragma once

#include "systems/SpriteSettings.h"

#include <memory>

class SpriteSheet;

/**
 * @brief Component that shows a picture at an entity's place
 *
 * Transform gives the position, size, tint and opacity. SpriteSystem draws it. Make one with SpriteSystem::Create().
 * Changing the picture, its columns, rows or smoothness needs a new one; everything else can change at any time.
 */
struct Sprite
{
    std::shared_ptr<SpriteSheet> sheet; ///< Shared resource
    SpriteSettings settings;
    double startedAt = 0.0; ///< On SpriteSystem's clock. The same start keeps pictures in step.

    /// Play these frames from the first one on, from now
    void Play(int frame, int frames, float fps, bool loop);
    bool IsOver() const;
};
