#pragma once

#include "util/Shader.h"
#include "util/Mesh.h"
#include "util/SpriteSheet.h"

#include <memory>
#include <string>
#include <unordered_map>

class ResourceManager
{
public:
    static ResourceManager &GetInstance()
    {
        static ResourceManager instance;
        return instance;
    }

    std::shared_ptr<Shader> GetShader(const std::string &shaderSrc);
    std::shared_ptr<Mesh> GetMesh(const std::string &meshSrc);
    /// The same file cut another way, or with other edges, is another sheet.
    std::shared_ptr<SpriteSheet> GetSpriteSheet(const std::string &path, int columns, int rows, bool smooth);
    void Shutdown();

private:
    ResourceManager() = default;
    std::unordered_map<std::string, std::shared_ptr<Shader>> shaders;
    std::unordered_map<std::string, std::shared_ptr<Mesh>> meshes;

    std::unordered_map<std::string, std::shared_ptr<SpriteSheet>> spriteSheets;

    // Make constructor, copy constructor, and assignment operator private
    ResourceManager(const ResourceManager &) = delete;
    ResourceManager &operator=(const ResourceManager &) = delete;
};
