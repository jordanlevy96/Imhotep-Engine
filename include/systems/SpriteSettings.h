/** @file SpriteSettings.h What a scene file says about a picture in the scene. No OpenGL, so tools can use it too. */
#pragma once

#include <glm/glm.hpp>

#include <string>

namespace YAML
{
    class Node;
}

/// How a picture stands in the scene
enum class SpriteFacing
{
    Camera, ///< Upright, always turned to the camera, such as a figure or a tree
    Ground  ///< Flat on the ground, or turned with the object's rotation, such as a path or a rug
};

/**
 * @brief Which picture an object shows, and how
 *
 * Read from a `Sprite` component of a scene file. Only `picture` is needed:
 * @code{.yaml}
 * - type: "Sprite"
 *   picture: "textures/figure.png"  # in the resource folder
 *   columns: 4           # the picture is a sheet of equal frames, 4 side by side ...
 *   rows: 2              # ... and 2 below each other. They count from 0, row by row from the top
 *   frame: 0             # the frame to show, or the first one to play
 *   frames: 4            # how many to play; 1 stands still
 *   fps: 8               # frames per second of game time
 *   loop: true           # false stops at the last frame
 *   pixelsPerUnit: 64    # so many pixels of the picture are one unit in the world, before the object's scale
 *   pivotX: 0.5          # the spot of a frame that is at the object's position: 0 left, 1 right
 *   pivotY: 0            # 0 bottom, 1 top. The start value is the feet, or the middle for facing: ground
 *   facing: "camera"     # or "ground"
 *   shadow: 0.4          # how dark its shadow on the ground is, 0 (none, the default) to 1. The sun says where it falls
 *   flip: false          # mirror left and right
 *   layer: 0             # a higher layer covers a lower one wherever they are
 *   smooth: true         # false keeps the pixels of pixel art sharp
 * @endcode
 */
struct SpriteSettings
{
    std::string picture;
    int columns = 1;
    int rows = 1;
    int frame = 0;
    int frames = 1;
    float fps = 8.0f;
    bool loop = true;
    float pixelsPerUnit = 64.0f;
    glm::vec2 pivot{0.5f, 0.0f};
    SpriteFacing facing = SpriteFacing::Camera;
    float shadow = 0.0f;
    bool flip = false;
    int layer = 0;
    bool smooth = true;

    /**
     * @param component The component's map; its `type` is ignored
     * @throws YAML::Exception, with the line, for an unknown field or a value the engine can't use
     */
    static SpriteSettings Read(const YAML::Node &component);

    /// The frame that shows after so many seconds
    int FrameAt(double seconds) const;

    /// Whether all frames have been played. Never for a picture that loops or stands still.
    bool IsOverAt(double seconds) const;
};
