/** @file SpriteSheet.h A picture file on the graphics card, cut into its frames. */
#pragma once

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <string>

/**
 * @brief A picture file cut into equal frames, each a layer of one array texture
 *
 * A layer per frame, instead of one large picture, keeps a frame's neighbors out of its edges when it is drawn small.
 * Colors are multiplied by their opacity, so soft edges don't pick up the color of see-through pixels.
 *
 * @note Main thread with a current OpenGL context only. ResourceManager shares sheets and frees them with the context.
 */
class SpriteSheet
{
public:
    /// @throws std::runtime_error, in words for the user, if the file can't be read or cut that way
    SpriteSheet(const std::string &path, int columns, int rows, bool smooth);
    ~SpriteSheet();
    SpriteSheet(const SpriteSheet &) = delete;
    SpriteSheet &operator=(const SpriteSheet &) = delete;

    GLuint GetTexture() const { return m_texture; }
    /// Width and height of one frame in pixels
    const glm::ivec2 &GetFrameSize() const { return m_frameSize; }

private:
    GLuint m_texture = 0;
    glm::ivec2 m_frameSize{0};
};
