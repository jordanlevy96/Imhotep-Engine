/** @file PictureThumbnail.cpp Cuts out a picture's first frame and averages it down. */
#include "editor/PictureThumbnail.h"

#include "systems/SpriteSettings.h"
#include "util/ResourceFolders.h"

#define STB_IMAGE_WRITE_STATIC // So this copy can't clash with other files that also implement stb_image_write.
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image.h>
#include <stb_image_write.h>

#include <glm/glm.hpp>
#include <yaml-cpp/binary.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <vector>

namespace
{
    using Pixels = std::unique_ptr<unsigned char, void (*)(void *)>;
    constexpr size_t kMostKept = 400;

    /// Averages the pixels under each new one, counting see-through ones less, so that edges keep their color.
    std::vector<unsigned char> Shrink(const unsigned char *source, int rowLength, const glm::ivec2 &from, const glm::ivec2 &to)
    {
        std::vector<unsigned char> result(static_cast<size_t>(to.x) * to.y * 4);
        for (int y = 0; y < to.y; ++y)
        {
            for (int x = 0; x < to.x; ++x)
            {
                const glm::ivec2 first(x * from.x / to.x, y * from.y / to.y);
                const glm::ivec2 last = glm::max(glm::ivec2((x + 1) * from.x / to.x, (y + 1) * from.y / to.y), first + 1);
                glm::vec4 sum(0.0f);
                for (int j = first.y; j < last.y; ++j)
                {
                    for (int i = first.x; i < last.x; ++i)
                    {
                        const unsigned char *pixel = source + (static_cast<size_t>(j) * rowLength + i) * 4;
                        sum += glm::vec4(glm::vec3(pixel[0], pixel[1], pixel[2]) * static_cast<float>(pixel[3]), pixel[3]);
                    }
                }
                unsigned char *pixel = &result[(static_cast<size_t>(y) * to.x + x) * 4];
                for (int i = 0; i < 3 && sum.w > 0.0f; ++i)
                {
                    pixel[i] = static_cast<unsigned char>(sum[i] / sum.w + 0.5f);
                }
                pixel[3] = static_cast<unsigned char>(sum.w / static_cast<float>((last.x - first.x) * (last.y - first.y)) + 0.5f);
            }
        }
        return result;
    }

    std::string Make(const std::string &file, const SpriteSettings &sprite, int size)
    {
        glm::ivec2 whole(0);
        int channels = 0;
        stbi_set_flip_vertically_on_load(0);
        const Pixels pixels(stbi_load(file.c_str(), &whole.x, &whole.y, &channels, 4), stbi_image_free);
        stbi_set_flip_vertically_on_load(1); // The engine's setting (EngineCore.cpp)
        const glm::ivec2 cut(std::max(sprite.columns, 1), std::max(sprite.rows, 1));
        const glm::ivec2 frame = whole / cut;
        if (!pixels || frame.x < 1 || frame.y < 1)
        {
            return "";
        }
        const int place = std::clamp(sprite.frame, 0, cut.x * cut.y - 1);
        const size_t start = static_cast<size_t>(place / cut.x * frame.y) * whole.x + static_cast<size_t>(place % cut.x * frame.x);
        const float scale = std::min(1.0f, static_cast<float>(size) / static_cast<float>(std::max(frame.x, frame.y)));
        const glm::ivec2 small = glm::max(glm::ivec2(glm::vec2(frame) * scale + 0.5f), glm::ivec2(1));

        const std::vector<unsigned char> result = Shrink(pixels.get() + start * 4, whole.x, frame, small);
        std::vector<unsigned char> png;
        const auto append = [](void *context, void *data, int length)
        {
            auto &all = *static_cast<std::vector<unsigned char> *>(context);
            const auto *bytes = static_cast<const unsigned char *>(data);
            all.insert(all.end(), bytes, bytes + length);
        };
        if (!stbi_write_png_to_func(append, &png, small.x, small.y, 4, result.data(), small.x * 4) || png.empty())
        {
            return "";
        }
        return "data:image/png;base64," + YAML::EncodeBase64(png.data(), png.size());
    }
}

const std::string &PictureThumbnail::Get(const ResourceFolders &resources, const YAML::Node &picture, int size)
{
    static const std::string none;
    if (!picture.IsDefined() || picture.IsNull())
    {
        return none;
    }
    SpriteSettings sprite;
    try
    {
        picture.IsScalar() ? void(sprite.picture = picture.Scalar()) : void(sprite = SpriteSettings::Read(picture));
    }
    catch (const YAML::Exception &)
    {
        return none;
    }
    const std::string file = resources.Find(sprite.picture);
    std::error_code error;
    const auto saved = std::filesystem::last_write_time(file, error);
    if (error || !std::filesystem::is_regular_file(file, error))
    {
        return none;
    }
    const std::string key = file + "|" + std::to_string(saved.time_since_epoch().count()) + "|" + std::to_string(sprite.columns) + "|" +
                            std::to_string(sprite.rows) + "|" + std::to_string(sprite.frame) + "|" + std::to_string(size);
    if (const auto known = m_known.find(key); known != m_known.end())
    {
        return known->second;
    }
    if (m_known.size() >= kMostKept)
    {
        m_known.clear();
    }
    return m_known[key] = Make(file, sprite, size);
}
