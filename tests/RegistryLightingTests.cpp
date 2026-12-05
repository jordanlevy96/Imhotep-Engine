/** @file RegistryLightingTests.cpp Named light lookup for Registry::AttachLighting. */

#include "controllers/Registry.h"
#include "util/Logger.h"

#include <filesystem>

#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
    void Require(bool condition, const std::string &message)
    {
        if (!condition)
        {
            throw std::runtime_error(message);
        }
    }
}

int main()
{
    const auto logPath = std::filesystem::temp_directory_path() / "imhotep-registry-lighting.log";
    imhotep::Logger::GetInstance().Initialize(logPath.string());
    try
    {
        Registry &registry = Registry::GetInstance();

        EntityID sun = registry.RegisterEntity("sun");
        EntityID cube = registry.RegisterEntity("cube");

        Require(Registry::AttachLighting(cube, "sun"), "named light must attach");
        Require(registry.HasComponent<Lighting>(cube), "lit entity must have a Lighting component");
        Require(registry.GetComponent<Lighting>(cube).LightID == sun, "Lighting must reference the named light");

        EntityID unlit = registry.RegisterEntity("unlit");
        Require(!Registry::AttachLighting(unlit, "light"), "missing light name must not attach");
        Require(!registry.HasComponent<Lighting>(unlit), "missing light must leave the entity unlit");

        registry.DestroyEntity(sun);
        EntityID other = registry.RegisterEntity("other");
        Require(!Registry::AttachLighting(other, "sun"), "destroyed light must not be attached");
    }
    catch (const std::exception &error)
    {
        std::cerr << "[RegistryLightingTests] FAIL: " << error.what() << '\n';
        imhotep::Logger::GetInstance().Shutdown();
        return 1;
    }

    imhotep::Logger::GetInstance().Shutdown();
    std::cout << "[RegistryLightingTests] PASS\n";
    return 0;
}
