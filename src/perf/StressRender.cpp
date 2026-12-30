/**
 * @file StressRender.cpp
 * @brief GL context, lit cubes and camera for the stress benchmark's render timing
 */

#include "perf/StressRender.h"

#include "components/Lighting.h"
#include "components/RenderComponent.h"
#include "controllers/ResourceManager.h"
#include "controllers/WindowManager.h"
#include "systems/RenderSystem.h"
#include "systems/SpriteSystem.h"

#include <exception>

namespace imhotep::perf
{
    bool OpenStressRenderContext(const StressRenderConfig &config, StressRenderInfo &info, std::string &error)
    {
        WindowManager &windows = WindowManager::GetInstance();
        if (!windows.Initialize(config.width, config.height))
        {
            error = "could not open a window with an OpenGL context (rendering needs a display; "
                    "on headless Linux run under xvfb-run)";
            return false;
        }

        // Measure draw cost, not the display's refresh rate.
        windows.SetVSync(false);
        glEnable(GL_DEPTH_TEST);

        const glm::ivec2 framebuffer = windows.GetFramebufferSize();
        info.framebufferWidth = framebuffer.x;
        info.framebufferHeight = framebuffer.y;
        glViewport(0, 0, info.framebufferWidth, info.framebufferHeight);
        const GLubyte *renderer = glGetString(GL_RENDERER);
        const GLubyte *version = glGetString(GL_VERSION);
        info.glRenderer = renderer ? reinterpret_cast<const char *>(renderer) : "unknown";
        info.glVersion = version ? reinterpret_cast<const char *>(version) : "unknown";
        return true;
    }

    void CloseStressRenderContext()
    {
        // Meshes and shaders delete GL objects, so free them while the context is current.
        RenderSystem::Shutdown();
        ResourceManager::GetInstance().Shutdown();
        WindowManager::GetInstance().Shutdown();
    }

    bool AttachStressRenderComponents(Registry &registry, const std::string &resourceRoot,
                                      StressRenderInfo &info, std::string &error)
    {
        const std::string cube = resourceRoot + "models/cube.obj";
        const std::vector<EntityID> sceneEntities = registry.GetComponentSet<HierarchyComponent>().GetEntities();

        try
        {
            // Same setup as a scene file's light: an unlit marker cube with a warm color.
            const EntityID light = registry.RegisterEntity("stress_light");
            Transform &lightTransform = registry.GetComponent<Transform>(light);
            lightTransform.Pos = glm::vec3(0.0f, 0.0f, 150.0f);
            lightTransform.Color = glm::vec4(1.0f, 1.0f, 0.8f, 1.0f);
            RenderComponent marker(resourceRoot + "shaders/Basic.shader", cube);
            registry.RegisterComponent(light, marker);
            info.lightEntities = 1;

            // Every stress entity is a lit object, like scene-file entries with type "Lighting".
            const RenderComponent lit(resourceRoot + "shaders/Lighting.shader", cube);
            for (const EntityID id : sceneEntities)
            {
                // Color from the id, not the scene's RNG, so the ECS-only scene is unchanged.
                Transform &transform = registry.GetComponent<Transform>(id);
                transform.Color = glm::vec4(0.3f + 0.7f * static_cast<float>((id * 37) % 100) / 100.0f,
                                            0.3f + 0.7f * static_cast<float>((id * 61) % 100) / 100.0f,
                                            0.3f + 0.7f * static_cast<float>((id * 89) % 100) / 100.0f, 1.0f);
                RenderComponent render = lit;
                Lighting lighting(light);
                registry.RegisterComponent(id, render);
                registry.RegisterComponent(id, lighting);
            }
        }
        catch (const std::exception &e)
        {
            error = std::string("could not load the stress scene's shader or mesh: ") + e.what();
            return false;
        }

        info.drawnEntities = registry.GetComponentSet<RenderComponent>().GetEntities().size();
        return true;
    }

    bool AttachStressSprites(Registry &registry, const std::string &resourceRoot, StressRenderInfo &info, std::string &error)
    {
        try
        {
            SpriteSettings figure;
            figure.picture = "textures/placeholders/figure.png";
            figure.columns = figure.frames = 4;
            figure.rows = 3;
            SpriteSettings belt;
            belt.picture = "textures/placeholders/belt.png";
            belt.columns = belt.frames = 8;
            SpriteSettings crate;
            crate.picture = "textures/placeholders/crate.png";
            SpriteSettings tower;
            tower.picture = "textures/placeholders/tower.png";
            figure.shadow = belt.shadow = crate.shadow = tower.shadow = 0.4f; // Drawn only with a sun
            const SpriteSettings kinds[] = {figure, belt, crate, tower};
            for (const EntityID id : registry.GetComponentSet<HierarchyComponent>().GetEntities())
            {
                registry.GetComponent<Transform>(id).Pos.z = static_cast<float>((id * 37) % 100) / 5.0f;
                Sprite sprite = SpriteSystem::Create(resourceRoot, kinds[id % 4]);
                registry.RegisterComponent(id, sprite);
            }
        }
        catch (const std::exception &e)
        {
            error = std::string("could not load the stress scene's pictures: ") + e.what();
            return false;
        }
        info.drawnEntities = registry.GetComponentSet<Sprite>().Size();
        return true;
    }

    Camera MakeStressCamera(int framebufferWidth, int framebufferHeight)
    {
        Camera camera(static_cast<float>(framebufferWidth), static_cast<float>(framebufferHeight));
        // 45 degree FOV: at 260 units the view is about 215 units tall, enough for -100..100.
        camera.transform.Pos = glm::vec3(0.0f, 0.0f, 260.0f);
        camera.front = glm::vec3(0.0f, 0.0f, -1.0f);
        camera.up = glm::vec3(0.0f, 1.0f, 0.0f);
        return camera;
    }

    double CoveredPixelFraction(const std::vector<std::uint8_t> &rgb)
    {
        const size_t pixels = rgb.size() / 3;
        if (pixels == 0)
        {
            return 0.0;
        }
        const auto clear = [](float c) { return static_cast<int>(c * 255.0f + 0.5f); };
        const int r = clear(kStressClearColor[0]);
        const int g = clear(kStressClearColor[1]);
        const int b = clear(kStressClearColor[2]);
        size_t covered = 0;
        for (size_t i = 0; i < pixels; ++i)
        {
            if (rgb[i * 3] != r || rgb[i * 3 + 1] != g || rgb[i * 3 + 2] != b)
            {
                ++covered;
            }
        }
        return static_cast<double>(covered) / static_cast<double>(pixels);
    }
}
