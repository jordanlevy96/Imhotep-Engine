/** @file SpriteSheet.cpp Loads a picture file and uploads its frames. */

#include "util/SpriteSheet.h"

#include <stb_image.h>

#include <filesystem>
#include <memory>
#include <stdexcept>

SpriteSheet::SpriteSheet(const std::string &path, int columns, int rows, bool smooth)
{
    const std::string name = std::filesystem::path(path).filename().string();
    glm::ivec2 size(0);
    int channels = 0;
    stbi_set_flip_vertically_on_load(0);
    const std::unique_ptr<unsigned char, void (*)(void *)> pixels(stbi_load(path.c_str(), &size.x, &size.y, &channels, 4), stbi_image_free);
    stbi_set_flip_vertically_on_load(1); // The engine's setting (EngineCore.cpp)
    if (!pixels)
    {
        throw std::runtime_error("Can't read the picture " + path + ": " + stbi_failure_reason());
    }
    if (size.x % columns != 0 || size.y % rows != 0)
    {
        throw std::runtime_error(name + " is " + std::to_string(size.x) + " x " + std::to_string(size.y) +
                                 " pixels, which can't be cut into " + std::to_string(columns) + " x " +
                                 std::to_string(rows) + " equal frames");
    }
    GLint mostFrames = 0;
    GLint mostPixels = 0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &mostFrames);
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &mostPixels);
    m_frameSize = size / glm::ivec2(columns, rows);
    if (columns * rows > mostFrames || m_frameSize.x > mostPixels || m_frameSize.y > mostPixels)
    {
        throw std::runtime_error(name + " has more or larger frames than this graphics card takes (" +
                                 std::to_string(mostFrames) + " frames of " + std::to_string(mostPixels) + " pixels)");
    }

    unsigned char *const end = pixels.get() + static_cast<std::size_t>(size.x) * size.y * 4;
    for (unsigned char *pixel = pixels.get(); pixel != end; pixel += 4)
    {
        for (int i = 0; i < 3; ++i)
        {
            pixel[i] = static_cast<unsigned char>((pixel[i] * pixel[3] + 127) / 255);
        }
    }

    glGenTextures(1, &m_texture);
    glBindTexture(GL_TEXTURE_2D_ARRAY, m_texture);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, m_frameSize.x, m_frameSize.y, columns * rows, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, size.x);
    for (int frame = 0; frame < columns * rows; ++frame)
    {
        const std::size_t x = static_cast<std::size_t>(frame % columns) * m_frameSize.x;
        const std::size_t y = static_cast<std::size_t>(frame / columns) * m_frameSize.y;
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, frame, m_frameSize.x, m_frameSize.y, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                        pixels.get() + (y * size.x + x) * 4);
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, smooth ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST);
    if (smooth)
    {
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    }
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
}

SpriteSheet::~SpriteSheet()
{
    glDeleteTextures(1, &m_texture);
}
