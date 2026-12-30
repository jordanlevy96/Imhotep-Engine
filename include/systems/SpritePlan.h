/** @file SpritePlan.h Where the pictures of a scene go, in what order, and which can be drawn together. No OpenGL. */
#pragma once

#include "systems/SpriteSettings.h"

#include <array>
#include <cstddef>
#include <optional>
#include <vector>

class SpriteSheet;

/// A picture's rectangle in the world: a corner, and the sides that start there
struct SpriteQuad
{
    glm::vec3 corner{0.0f}; ///< The picture's bottom left
    glm::vec3 right{0.0f};
    glm::vec3 up{0.0f};

    /**
     * @param frameSize Pixels of a frame
     * @param world The object's place, turn and size. Turning it only turns pictures that face the ground.
     * @param cameraRight,cameraUp The picture's sides on the screen, unit length
     */
    static SpriteQuad Place(const SpriteSettings &sprite, const glm::ivec2 &frameSize, const glm::mat4 &world,
                            const glm::vec3 &cameraRight, const glm::vec3 &cameraUp);

    /**
     * @brief The shadow of a standing picture: the same picture, laid on the ground from its pivot, away from the sun
     *
     * A picture is flat, so its true shadow would be a line when the sun is right beside it. It keeps some width here,
     * and a low sun makes it no longer than MaxShadow times the picture's height.
     * @param standing Where Place() put the picture
     * @param sun Which way the light travels, unit length
     * @return None if the sun is below the ground or straight above
     */
    static std::optional<SpriteQuad> PlaceShadow(const SpriteQuad &standing, const SpriteSettings &sprite, const glm::vec3 &sun);

    static constexpr float MaxShadow = 3.0f;
};

/// Pictures of a layer are drawn in this order
enum class SpriteRank
{
    Ground, ///< Lies on the ground
    Shadow, ///< Falls on what lies there
    Standing
};

/// What decides when a picture is drawn, and with which others
struct SpriteItem
{
    const SpriteSheet *sheet = nullptr;
    int layer = 0;
    SpriteRank rank = SpriteRank::Standing;
    float distance = 0.0f; ///< How far from the camera the object's position is, along the way it looks
};

/**
 * @brief Sorts pictures so that each covers what is behind it, and groups them into draw calls
 *
 * By layer, then what lies on the ground, the shadows and what stands there, then from far to near. So what counts is where an
 * object stands, not how tall its picture is. Equal ones keep the order given.
 *
 * Neighbors in that order share a draw call as long as it doesn't need more than MaxSheets different sheets.
 * Keep one between frames to reuse its memory.
 */
class SpritePlan
{
public:
    static constexpr std::size_t MaxSheets = 8; ///< As in Sprite.shader

    struct Batch
    {
        std::size_t first = 0; ///< In Order()
        std::size_t count = 0;
        std::size_t sheetCount = 0;
        std::array<const SpriteSheet *, MaxSheets> sheets{};
    };

    /// Plan these pictures, replacing the last plan
    void Build(const std::vector<SpriteItem> &items);

    /// Indices of the items given to Build(), in drawing order
    const std::vector<std::size_t> &Order() const { return m_order; }
    const std::vector<Batch> &Batches() const { return m_batches; }
    /// For each entry of Order(), which of its batch's sheets it uses
    const std::vector<std::size_t> &Slots() const { return m_slots; }

private:
    std::vector<std::size_t> m_order;
    std::vector<std::size_t> m_slots;
    std::vector<Batch> m_batches;
};
