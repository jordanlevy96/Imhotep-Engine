/** @file SpriteSystem.cpp Hands the pictures of a scene to the graphics card, many in one call. */

#include "systems/SpriteSystem.h"
#include "components/WorldTransform.h"
#include "controllers/Registry.h"
#include "controllers/ResourceManager.h"
#include "systems/InstanceBuffer.h"
#include "systems/SpritePlan.h"
#include "util/SpriteSheet.h"

#include <glad/glad.h>

#include <cstddef>
#include <vector>

namespace
{
    double gameSeconds = 0.0;

    /// Texture units for the sheets, after the ones that the shadow map, backgrounds and UI use
    constexpr int FIRST_UNIT = 8;

    /// What Sprite.shader gets for each picture
    struct SpriteData
    {
        SpriteQuad quad;
        glm::vec4 tint;
        glm::vec2 frameAndSheet;
    };
    InstanceBuffer buffer(sizeof(SpriteData), {
        {4, 3, offsetof(SpriteData, quad) + offsetof(SpriteQuad, corner)},
        {5, 3, offsetof(SpriteData, quad) + offsetof(SpriteQuad, right)},
        {6, 3, offsetof(SpriteData, quad) + offsetof(SpriteQuad, up)},
        {7, 4, offsetof(SpriteData, tint)},
        {8, 2, offsetof(SpriteData, frameAndSheet)},
    });
    std::shared_ptr<Shader> shader;
    std::shared_ptr<Mesh> square;
}

void Sprite::Play(int frame, int frames, float fps, bool loop)
{
    settings.frame = frame;
    settings.frames = frames;
    settings.fps = fps;
    settings.loop = loop;
    startedAt = SpriteSystem::GetClock();
}

bool Sprite::IsOver() const
{
    return settings.IsOverAt(SpriteSystem::GetClock() - startedAt);
}

Sprite SpriteSystem::Create(const std::string &resourcePath, const SpriteSettings &settings)
{
    ResourceManager &resources = ResourceManager::GetInstance();
    Sprite sprite;
    sprite.sheet = resources.GetSpriteSheet(resourcePath + settings.picture, settings.columns, settings.rows, settings.smooth);
    sprite.settings = settings;
    sprite.startedAt = settings.loop ? 0.0 : gameSeconds; // What loops is in step with the rest; what plays once starts now.
    if (!shader)
    {
        shader = resources.GetShader(resourcePath + "shaders/Sprite.shader");
        square = resources.GetMesh(resourcePath + "models/square.obj");
    }
    return sprite;
}

void SpriteSystem::AdvanceClock(double seconds)
{
    gameSeconds += seconds;
}

double SpriteSystem::GetClock()
{
    return gameSeconds;
}

void SpriteSystem::Draw(const Camera &cam)
{
    Registry &registry = Registry::GetInstance();
    if (registry.GetComponentSet<Sprite>().Size() == 0)
    {
        return;
    }

    // Kept between frames to reuse their memory.
    static std::vector<SpriteItem> items;
    static std::vector<SpriteData> unsorted;
    static std::vector<SpriteData> sorted;
    static SpritePlan plan;
    items.clear();
    unsorted.clear();

    const glm::vec3 &eye = cam.transform.Pos;
    const glm::mat4 view = glm::lookAt(eye, eye + cam.front, cam.up);
    const glm::vec3 right(view[0][0], view[1][0], view[2][0]);
    const glm::vec3 up(view[0][1], view[1][1], view[2][1]);
    registry.ForEach<Sprite>([&](EntityID id, Sprite &sprite)
    {
        const glm::mat4 &world = registry.GetComponent<WorldTransform>(id).matrix;
        const glm::vec4 &color = registry.GetComponent<Transform>(id).Color;
        const SpriteSettings &settings = sprite.settings;
        items.push_back({sprite.sheet.get(), settings.layer, settings.facing, glm::dot(glm::vec3(world[3]) - eye, cam.front)});
        unsorted.push_back({SpriteQuad::Place(settings, sprite.sheet->GetFrameSize(), world, right, up),
                            glm::vec4(glm::vec3(color) * color.a, color.a), // As the sheet's own colors
                            glm::vec2(settings.FrameAt(gameSeconds - sprite.startedAt), 0.0f)});
    });
    if (items.empty())
    {
        return;
    }
    plan.Build(items);
    sorted.clear();
    for (std::size_t i = 0; i < plan.Order().size(); ++i)
    {
        sorted.push_back(unsorted[plan.Order()[i]]);
        sorted.back().frameAndSheet.y = static_cast<float>(plan.Slots()[i]);
    }
    buffer.Upload(sorted.data(), sorted.size());

    shader->Use();
    shader->SetMat4("worldToScreen", cam.Projection * view);
    for (int i = 0; i < static_cast<int>(SpritePlan::MaxSheets); ++i)
    {
        shader->SetInt("sheets[" + std::to_string(i) + "]", FIRST_UNIT + i);
    }

    // Tested against the 3D objects, but not against each other. The offset keeps what lies on a floor in front of it.
    const GLboolean blended = glIsEnabled(GL_BLEND);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.0f, -1.0f);
    for (const SpritePlan::Batch &batch : plan.Batches())
    {
        for (std::size_t i = 0; i < batch.sheetCount; ++i)
        {
            glActiveTexture(GL_TEXTURE0 + FIRST_UNIT + static_cast<GLenum>(i));
            glBindTexture(GL_TEXTURE_2D_ARRAY, batch.sheets[i]->GetTexture());
        }
        buffer.Draw(*square, batch.first, batch.count);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (!blended)
    {
        glDisable(GL_BLEND);
    }
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(0);
}

void SpriteSystem::Shutdown()
{
    buffer.Shutdown();
    shader.reset();
    square.reset();
}
