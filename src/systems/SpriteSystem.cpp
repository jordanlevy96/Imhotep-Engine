/** @file SpriteSystem.cpp Hands the pictures of a scene to the graphics card, many in one call. */

#include "systems/SpriteSystem.h"
#include "components/WorldTransform.h"
#include "controllers/Registry.h"
#include "controllers/ResourceManager.h"
#include "systems/InstanceBuffer.h"
#include "systems/RenderSystem.h"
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

    /// The camera's sides, which standing pictures share
    struct View
    {
        glm::mat4 matrix;
        glm::vec3 right;
        glm::vec3 up;

        explicit View(const Camera &cam)
            : matrix(glm::lookAt(cam.transform.Pos, cam.transform.Pos + cam.front, cam.up)),
              right(matrix[0][0], matrix[1][0], matrix[2][0]), up(matrix[0][1], matrix[1][1], matrix[2][1])
        {
        }
    };

    SpriteQuad PlaceSprite(const Sprite &sprite, const glm::mat4 &world, const View &view)
    {
        return SpriteQuad::Place(sprite.settings, sprite.sheet->GetFrameSize(), world, view.right, view.up);
    }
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

SpriteQuad SpriteSystem::GetQuad(EntityID entity, const Camera &cam)
{
    Registry &registry = Registry::GetInstance();
    return PlaceSprite(registry.GetComponent<Sprite>(entity), registry.GetComponent<WorldTransform>(entity).matrix, View(cam));
}

void SpriteSystem::DrawShapes(const Camera &cam, const std::function<std::optional<glm::vec4>(EntityID)> &colorOf)
{
    DrawAll(cam, &colorOf);
}

void SpriteSystem::DrawAll(const Camera &cam, const std::function<std::optional<glm::vec4>(EntityID)> *colorOf)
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
    const View view(cam);
    const SceneEnvironment &environment = RenderSystem::GetEnvironment();
    const float shadows = colorOf || environment.sunIntensity <= 0.0f ? 0.0f : environment.sunShadows;
    const glm::vec3 sun = shadows > 0.0f ? glm::normalize(RenderSystem::GetSunDirection(cam)) : glm::vec3(0.0f);
    registry.ForEach<Sprite>([&](EntityID id, Sprite &sprite)
    {
        const glm::mat4 &world = registry.GetComponent<WorldTransform>(id).matrix;
        glm::vec4 color = registry.GetComponent<Transform>(id).Color;
        if (colorOf)
        {
            const auto plain = (*colorOf)(id);
            if (!plain)
            {
                return;
            }
            color = *plain;
        }
        const SpriteSettings &settings = sprite.settings;
        const bool lies = settings.facing == SpriteFacing::Ground;
        const float distance = glm::dot(glm::vec3(world[3]) - eye, cam.front);
        const SpriteQuad quad = PlaceSprite(sprite, world, view);
        const glm::vec2 frame(settings.FrameAt(gameSeconds - sprite.startedAt), 0.0f);
        items.push_back({sprite.sheet.get(), settings.layer, lies ? SpriteRank::Ground : SpriteRank::Standing, distance});
        unsorted.push_back({quad, glm::vec4(glm::vec3(color) * color.a, color.a), frame}); // As the sheet's own colors
        if (const float dark = settings.shadow * shadows * color.a; dark > 0.0f && !lies)
        {
            if (const auto shadow = SpriteQuad::PlaceShadow(quad, settings, sun))
            {
                items.push_back({sprite.sheet.get(), settings.layer, SpriteRank::Shadow, distance});
                unsorted.push_back({*shadow, glm::vec4(0.0f, 0.0f, 0.0f, dark), frame}); // The same picture in black
            }
        }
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
    shader->SetMat4("worldToScreen", cam.Projection * view.matrix);
    shader->SetBool("onlyShape", colorOf != nullptr);
    for (int i = 0; i < static_cast<int>(SpritePlan::MaxSheets); ++i)
    {
        shader->SetInt("sheets[" + std::to_string(i) + "]", FIRST_UNIT + i);
    }

    // Tested against the 3D objects, but not against each other. The offset keeps what lies on a floor in front of it.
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
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(0);
}

void SpriteSystem::Draw(const Camera &cam)
{
    const GLboolean blended = glIsEnabled(GL_BLEND);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    DrawAll(cam, nullptr);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (!blended)
    {
        glDisable(GL_BLEND);
    }
}

void SpriteSystem::Shutdown()
{
    buffer.Shutdown();
    shader.reset();
    square.reset();
}
