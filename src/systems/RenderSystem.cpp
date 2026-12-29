#include "systems/RenderSystem.h"
#include "systems/ShadowMap.h"
#include "controllers/Registry.h"
#include "components/WorldTransform.h"
#include "util/TransformUtils.h"
#include "util/Logger.h"

#include <glad/glad.h>

#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

static Registry *registry = &Registry::GetInstance();
static SceneEnvironment environment;
static ShadowMap shadowMap;
static std::optional<ShadowView> shadowView; // What shadowMap holds for the next Update(), if anything

/// Texture unit for the shadow map, away from the first ones that backgrounds and UI use.
static constexpr int SHADOW_UNIT = 7;

static glm::mat4 ViewMatrix(const Camera &cam)
{
    const glm::vec3 &viewer = cam.transform.Pos;
    return glm::lookAt(viewer, viewer + cam.front, cam.up);
}

template <>
void RenderSystem::RenderEntity<Lighting>(EntityID id, Camera *cam)
{
    Lighting lightComp = registry->GetComponent<Lighting>(id);
    RenderComponent &rc = registry->GetComponent<RenderComponent>(id);
    Transform &lightTrans = registry->GetComponent<Transform>(lightComp.LightID);
    WorldTransform &lightWorld = registry->GetComponent<WorldTransform>(lightComp.LightID);

    // Extract world position from world matrix
    glm::vec3 worldLightPos = glm::vec3(lightWorld.matrix[3]);

    rc.AddUniform("lightColor", glm::vec3(lightTrans.Color), UniformTypeMap::vec3);
    rc.AddUniform("lightPos", worldLightPos, UniformTypeMap::vec3);
}

template <>
void RenderSystem::RenderEntity<RenderComponent>(EntityID id, Camera *cam)
{
    // Get world transform (computed by HierarchySystem)
    WorldTransform &wt = registry->GetComponent<WorldTransform>(id);
    Transform &t = registry->GetComponent<Transform>(id); // Only for Color
    RenderComponent rc = registry->GetComponent<RenderComponent>(id);

    // Color is NOT affected by hierarchy (as per design doc)
    rc.AddUniform("objectColor", t.Color, UniformTypeMap::vec4);
    rc.shader->Use();

    // Use pre-computed world matrix directly
    rc.AddUniform("model", wt.matrix, UniformTypeMap::mat4);
    rc.AddUniform("normalMatrix", TransformUtils::calculateNormalMatrix(wt.matrix), UniformTypeMap::mat3);

    if (!registry->HasComponent<Lighting>(id))
    {
        // Shaders keep uniforms between draws; without this the object would get the last lit object's light.
        rc.AddUniform("lightColor", glm::vec3(0.0f), UniformTypeMap::vec3);
    }

    rc.shader->SetUniforms(rc.uniforms);

    glBindVertexArray(rc.mesh->VAO);
    glDrawElements(GL_TRIANGLES, rc.mesh->indices.size(), GL_UNSIGNED_INT, 0);
    glBindVertexArray(0);
    glUseProgram(0);
}

void RenderSystem::SetEnvironment(const SceneEnvironment &newEnvironment)
{
    environment = newEnvironment;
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
}

void RenderSystem::DrawShadows(const Camera &cam, std::optional<float> groundHeight)
{
    shadowView.reset();
    if (shadowMap.GetSize() == 0 || environment.sunIntensity <= 0.0f || environment.sunShadows <= 0.0f)
    {
        return;
    }

    struct Drawable
    {
        const Mesh *mesh;
        const glm::mat4 *world;
    };
    // Kept between frames to reuse their memory.
    static std::vector<ShadowObject> objects;
    static std::vector<Drawable> drawables;
    objects.clear();
    drawables.clear();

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

    const auto view = ShadowView::Fit(objects, cam.Projection * ViewMatrix(cam), environment.sunDirection, shadowMap.GetSize(),
                                      groundHeight);
    if (!view || view->casters.empty() || !shadowMap.Begin(*view))
    {
        return;
    }
    for (const std::size_t caster : view->casters)
    {
        shadowMap.Draw(*drawables[caster].mesh, *drawables[caster].world);
    }
    shadowMap.End();
    shadowView = view;
}

void RenderSystem::SetShadowUniforms(const Shader &shader)
{
    shadowMap.Bind(SHADOW_UNIT);
    shader.SetVec3("sunDirection", environment.sunDirection);
    shader.SetInt("sunShadowMap", SHADOW_UNIT);
    shader.SetFloat("sunShadows", shadowView ? environment.sunShadows : 0.0f);
    if (shadowView)
    {
        shader.SetMat4("worldToSunShadowMap", shadowView->worldToMap);
        shader.SetFloat("sunShadowPixel", shadowView->pixelSize);
    }
}

void RenderSystem::SetFrameUniforms(const Camera &cam)
{
    const glm::vec3 &viewer = cam.transform.Pos;
    const glm::mat4 view = ViewMatrix(cam);

    std::unordered_set<const Shader *> done;
    registry->ForEach<RenderComponent>([&](EntityID, RenderComponent &rc)
    {
        if (!done.insert(rc.shader.get()).second)
        {
            return;
        }
        rc.shader->Use();
        rc.shader->SetMat4("view", view);
        rc.shader->SetMat4("projection", cam.Projection);
        rc.shader->SetVec3("viewPos", viewer);
        rc.shader->SetVec3("sunColor", environment.sunColor);
        rc.shader->SetFloat("sunIntensity", environment.sunIntensity);
        rc.shader->SetVec3("ambientSky", environment.ambientSky);
        rc.shader->SetVec3("ambientGround", environment.ambientGround);
        rc.shader->SetFloat("exposure", environment.exposure);
        SetShadowUniforms(*rc.shader);
    });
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

    SetFrameUniforms(*cam);

    // Process lighting entities
    registry->ForEach<Lighting>([cam](EntityID id, Lighting &)
    {
        RenderEntity<Lighting>(id, cam);
    });

    // Process render entities
    registry->ForEach<RenderComponent>([cam](EntityID id, RenderComponent &)
    {
        RenderEntity<RenderComponent>(id, cam);
    });

    // Disable blending after rendering
    glDisable(GL_BLEND);

    // The map is a frame old from here on; no shadows are better than stale ones.
    shadowView.reset();
}

const SceneEnvironment &RenderSystem::GetEnvironment()
{
    return environment;
}
