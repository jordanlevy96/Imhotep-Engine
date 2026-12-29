/** @file GroundTests.cpp The tiled ground, drawn. Needs a window, so it runs with the render tests. */

#include "Camera.h"
#include "support/SceneSquare.h"
#include "systems/TiledBackgroundRenderer.h"
#include "util/Shader.h" // TiledBackgroundRenderer.h only names it

TEST_CASE("The ground has no holes, whichever way the camera looks")
{
    TiledBackgroundRenderer &ground = TiledBackgroundRenderer::GetInstance();
    // VaporQube's tiles (res/scripts/backgrounds/TiledBackground.lua), without mountains.
    TiledBackgroundConfig config;
    config.enabled = true;
    config.farDistance = 250.0f;
    config.cacheSlots = 128;
    config.maxUploadsPerFrame = 128;
    config.tileResolution = 16;
    config.heightResolution = 16;
    config.tileWorldSize = 1024.0f;
    config.lodCount = 16;
    ground.Configure(config);
    REQUIRE(ground.Initialize());

    const glm::ivec2 window = WindowManager::GetInstance().GetFramebufferSize();
    glViewport(0, 0, window.x, window.y);
    Camera camera(static_cast<float>(window.x), static_cast<float>(window.y));
    camera.transform.Pos = glm::vec3(9.0f, 19.0f, 54.1f);
    for (int degrees = 0; degrees < 360; degrees += 5)
    {
        CAPTURE(degrees);
        camera.SetYawPitch(static_cast<float>(degrees), 0.0f);
        FillRect(0, 0, window.x, window.y, {0.0f, 1.0f, 0.0f});
        ground.Render(&camera, 0.0f);
        std::vector<std::uint8_t> rgb;
        std::string error;
        REQUIRE_MESSAGE(FrameCapture::ReadBackBuffer(window.x, window.y, rgb, error), error);
        const Picture picture{window.x, window.y, rgb};
        int missing = 0;
        for (int y = 0; y < window.y * 2 / 5; y += 4)
        {
            for (int x = 0; x < window.x; x += 4)
            {
                missing += picture.At(x, y) == Color{0, 255, 0};
            }
        }
        CHECK_MESSAGE(missing < 5, missing, " of the pixels looked at show no ground"); // One on a seam is fine.
    }
    ground.Shutdown();
}
