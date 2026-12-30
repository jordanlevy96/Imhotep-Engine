#include "systems/RenderSystem.h"
#include "systems/DrawPlan.h"
#include "systems/InstanceBuffer.h"
#include "systems/ShadowMap.h"
#include "systems/SpriteSystem.h"
#include "controllers/Registry.h"
#include "components/WorldTransform.h"
#include "util/TransformUtils.h"
#include "util/Logger.h"

#include <glad/glad.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <iterator>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

static Registry *registry = &Registry::GetInstance();
static SceneEnvironment environment;
static std::optional<SkySun> skySun;
static bool skyInWorld = false;
static glm::vec3 sunDirection(0.0f, -1.0f, 0.0f); // Of the picture being drawn
static ShadowMap shadowMap;
static std::string brokenShaderPath; // Stands in for shaders with a problem; empty: none does
static std::optional<ShadowView> shadowView; // What shadowMap holds for the next Update(), if anything

/// Texture unit for the shadow map, away from the first ones that backgrounds and UI use.
static constexpr int SHADOW_UNIT = 7;

/// What a shader gets for each object, as include/Object.glsl declares it
struct ObjectData
{
    glm::mat4 model;
    glm::mat3 normalMatrix;
    glm::vec4 color;
    glm::vec3 lampColor;
    glm::vec3 lampPos;
};
static InstanceBuffer objectBuffer(sizeof(ObjectData), {
    {4, 4, offsetof(ObjectData, model)},
    {5, 4, offsetof(ObjectData, model) + sizeof(glm::vec4)},
    {6, 4, offsetof(ObjectData, model) + 2 * sizeof(glm::vec4)},
    {7, 4, offsetof(ObjectData, model) + 3 * sizeof(glm::vec4)},
    {8, 3, offsetof(ObjectData, normalMatrix)},
    {9, 3, offsetof(ObjectData, normalMatrix) + sizeof(glm::vec3)},
    {10, 3, offsetof(ObjectData, normalMatrix) + 2 * sizeof(glm::vec3)},
    {11, 4, offsetof(ObjectData, color)},
    {12, 3, offsetof(ObjectData, lampColor)},
    {13, 3, offsetof(ObjectData, lampPos)},
});

static glm::mat4 ViewMatrix(const Camera &cam)
{
    const glm::vec3 &viewer = cam.transform.Pos;
    return glm::lookAt(viewer, viewer + cam.front, cam.up);
}

void RenderSystem::SetEnvironment(const SceneEnvironment &newEnvironment)
{
    environment = newEnvironment;
}

void RenderSystem::SetSkySun(const std::optional<SkySun> &sun)
{
    skySun = sun;
}

const std::optional<SkySun> &RenderSystem::GetSkySun()
{
    return skySun;
}

void RenderSystem::SetSkyInWorld(bool inWorld)
{
    skyInWorld = inWorld;
}

bool RenderSystem::IsSkyInWorld()
{
    return skyInWorld;
}

glm::vec3 RenderSystem::GetSunDirection(const Camera &cam)
{
    // A place on the screen is in no particular direction without perspective.
    if (!environment.sunFollowsSky || !skySun || (!skySun->direction && cam.IsOrthographic()))
    {
        return environment.sunDirection;
    }
    // Untouched, a camera looks along -Z.
    const glm::mat4 view = skyInWorld ? glm::mat4(1.0f) : ViewMatrix(cam);
    return skySun->LightDirection(cam.Projection * view, environment.sunRaise);
}

void RenderSystem::InitializeBrokenShader(const std::string &resourcePath)
{
    brokenShaderPath = resourcePath + "shaders/BrokenShader.shader";
    ResourceManager::GetInstance().GetShader(brokenShaderPath);
}

void RenderSystem::InitializeShadows(const std::string &resourcePath, int mapSize)
{
    shadowView.reset();
    shadowMap.Initialize(resourcePath + "shaders/ShadowDepth.shader", mapSize);
}

void RenderSystem::Shutdown()
{
    shadowView.reset();
    shadowMap.Shutdown();
    brokenShaderPath.clear();
    objectBuffer.Shutdown();
    SpriteSystem::Shutdown();
}

void RenderSystem::DrawShadows(const Camera &cam, std::optional<float> groundHeight)
{
    shadowView.reset();
    sunDirection = GetSunDirection(cam);
    if (shadowMap.GetSize() == 0 || environment.sunIntensity <= 0.0f || environment.sunShadows <= 0.0f)
    {
        return;
    }

    // Kept between frames to reuse their memory.
    static std::vector<ShadowObject> objects;
    static std::vector<ShadowMap::Caster> drawables;
    static std::vector<ShadowMap::Caster> casters;
    objects.clear();
    drawables.clear();
    casters.clear();

    std::unordered_map<const Shader *, bool> lit;
    registry->ForEach<RenderComponent>([&](EntityID id, RenderComponent &rc)
    {
        const auto [shader, isNew] = lit.try_emplace(rc.shader.get(), false);
        if (isNew)
        {
            shader->second = rc.shader->HasUniform("sunShadowMap");
        }
        if (!shader->second)
        {
            return;
        }
        const glm::mat4 &world = registry->GetComponent<WorldTransform>(id).matrix;
        const float radius = rc.mesh->boundsRadius * TransformUtils::calculateMaxStretch(world);
        const bool solid = registry->GetComponent<Transform>(id).Color.a >= 1.0f;
        objects.push_back({glm::vec3(world * glm::vec4(rc.mesh->boundsCenter, 1.0f)), radius, solid});
        drawables.push_back({rc.mesh.get(), &world});
    });

    const auto view = ShadowView::Fit(objects, cam.Projection * ViewMatrix(cam), sunDirection, shadowMap.GetSize(), groundHeight);
    if (!view || view->casters.empty() || !shadowMap.Begin(*view))
    {
        return;
    }
    for (const std::size_t caster : view->casters)
    {
        casters.push_back(drawables[caster]);
    }
    shadowMap.Draw(casters);
    shadowMap.End();
    shadowView = view;
}

void RenderSystem::SetShadowUniforms(const Shader &shader)
{
    shadowMap.Bind(SHADOW_UNIT);
    shader.SetVec3("sunDirection", sunDirection);
    shader.SetInt("sunShadowMap", SHADOW_UNIT);
    shader.SetFloat("sunShadows", shadowView ? environment.sunShadows : 0.0f);
    if (shadowView)
    {
        shader.SetMat4("worldToSunShadowMap", shadowView->worldToMap);
        shader.SetFloat("sunShadowPixel", shadowView->pixelSize);
    }
}

void RenderSystem::SetFrameUniforms(const Shader &shader, const Camera &cam)
{
    shader.SetMat4("view", ViewMatrix(cam));
    shader.SetMat4("projection", cam.Projection);
    // Without perspective every object is seen from the same direction, as if from very far away.
    shader.SetVec3("viewPos", cam.transform.Pos - (cam.IsOrthographic() ? cam.front * 100000.0f : glm::vec3(0.0f)));
    shader.SetVec3("sunColor", environment.sunColor);
    shader.SetFloat("sunIntensity", environment.sunIntensity);
    shader.SetVec3("ambientSky", environment.ambientSky);
    shader.SetVec3("ambientGround", environment.ambientGround);
    shader.SetFloat("exposure", environment.exposure);
    SetShadowUniforms(shader);
}

std::string RenderSystem::FindShaderProblem(const RenderComponent &object)
{
    for (const std::string name : {"model", "objectColor"})
    {
        const GLint location = glGetUniformLocation(object.shader->ID, name.c_str());
        if (location == -1 || object.uniforms.count({name, UniformTypeMap::mat4}) != 0)
        {
            continue;
        }
        float value[16] = {}; // A shader may give it a value of its own.
        glGetUniformfv(object.shader->ID, location, value);
        if (std::all_of(std::begin(value), std::end(value), [](float number) { return number == 0.0f; }))
        {
            return std::filesystem::path(object.shader->path).filename().string() +
                   " can't draw its objects, so they are pink: it expects the uniform " + name + ", and nothing sets it. " +
                   "Use #include \"include/Object.glsl\" instead: see \"Shaders for scene objects\" in API_CONTRACTS.md.";
        }
    }
    return "";
}

void RenderSystem::DrawObjects(const Camera &cam)
{
    // Kept between frames to reuse their memory.
    static std::vector<DrawItem> items;
    static std::vector<ObjectData> unsorted;
    static std::vector<ObjectData> sorted;
    static std::vector<RenderComponent *> components;
    static DrawPlan plan;
    items.clear();
    unsorted.clear();
    components.clear();

    registry->ForEach<RenderComponent>([&](EntityID id, RenderComponent &rc)
    {
        const glm::mat4 &world = registry->GetComponent<WorldTransform>(id).matrix;
        const glm::vec4 &color = registry->GetComponent<Transform>(id).Color; // Children don't inherit it.

        DrawItem item;
        item.shader = rc.shader.get();
        item.mesh = rc.mesh.get();
        item.solid = color.a >= 1.0f;
        item.alone = !rc.uniforms.empty();
        items.push_back(item);
        ObjectData data{world, TransformUtils::calculateNormalMatrix(world), color, glm::vec3(0.0f), glm::vec3(0.0f)};
        if (registry->HasComponent<Lighting>(id))
        {
            const EntityID light = registry->GetComponent<Lighting>(id).LightID;
            data.lampColor = glm::vec3(registry->GetComponent<Transform>(light).Color);
            data.lampPos = glm::vec3(registry->GetComponent<WorldTransform>(light).matrix[3]);
        }
        unsorted.push_back(data);
        components.push_back(&rc);
    });
    if (items.empty())
    {
        return;
    }

    plan.Build(items);
    sorted.clear();
    for (const std::size_t index : plan.Order())
    {
        sorted.push_back(unsorted[index]);
    }
    objectBuffer.Upload(sorted.data(), sorted.size());

    std::unordered_set<const Shader *> ready;
    for (const DrawBatch &batch : plan.Batches())
    {
        const std::size_t index = plan.Order()[batch.first];
        const DrawItem &item = items[index];
        RenderComponent &rc = *components[index];
        Shader *shader = rc.shader.get();
        if (const std::string problem = FindShaderProblem(rc); !problem.empty())
        {
            static std::unordered_set<std::string> logged;
            if (logged.insert(shader->path).second)
            {
                LOG_WARNING("{}", problem);
            }
            if (!brokenShaderPath.empty())
            {
                shader = ResourceManager::GetInstance().GetShader(brokenShaderPath).get();
            }
        }
        shader->Use();
        if (ready.insert(shader).second)
        {
            SetFrameUniforms(*shader, cam);
        }
        if (item.alone)
        {
            shader->SetUniforms(rc.uniforms);
        }
        objectBuffer.Draw(*item.mesh, batch.first, batch.count);
    }
    glUseProgram(0);
}

void RenderSystem::Update(Camera *cam, float delta)
{
    // Log system info only once at startup
    static bool logged = false;
    if (!logged)
    {
        size_t lightingCount = registry->GetComponentSet<Lighting>().Size();
        size_t renderCount = registry->GetComponentSet<RenderComponent>().Size();
        LOG_INFO("RenderSystem initialized - {} Lighting entities, {} RenderComponent entities", lightingCount, renderCount);
        logged = true;
    }

    // Enable blending for transparency support
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    sunDirection = GetSunDirection(*cam);
    DrawObjects(*cam);
    SpriteSystem::Draw(*cam);

    // Disable blending after rendering
    glDisable(GL_BLEND);

    // The map is a frame old from here on; no shadows are better than stale ones.
    shadowView.reset();
}

const SceneEnvironment &RenderSystem::GetEnvironment()
{
    return environment;
}
