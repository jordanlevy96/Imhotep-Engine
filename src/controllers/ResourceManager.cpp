#include "controllers/ResourceManager.h"

std::shared_ptr<Shader> ResourceManager::GetShader(const std::string &shaderSrc)
{
    auto it = shaders.find(shaderSrc);
    if (it != shaders.end())
    {
        return it->second;
    }

    std::shared_ptr<Shader> shader = std::make_shared<Shader>(shaderSrc);
    shaders[shaderSrc] = shader;
    return shader;
}

std::shared_ptr<Mesh> ResourceManager::GetMesh(const std::string &meshSrc)
{
    auto it = meshes.find(meshSrc);
    if (it != meshes.end())
    {
        return it->second;
    }

    std::shared_ptr<Mesh> mesh = std::make_shared<Mesh>(meshSrc);
    meshes[meshSrc] = mesh;
    return mesh;
}

std::shared_ptr<SpriteSheet> ResourceManager::GetSpriteSheet(const std::string &path, int columns, int rows, bool smooth)
{
    const std::string key = path + "|" + std::to_string(columns) + "|" + std::to_string(rows) + (smooth ? "|smooth" : "|sharp");
    std::shared_ptr<SpriteSheet> &sheet = spriteSheets[key];
    if (!sheet)
    {
        sheet = std::make_shared<SpriteSheet>(path, columns, rows, smooth);
    }
    return sheet;
}

void ResourceManager::Shutdown()
{
    spriteSheets.clear();
    // Clear meshes before shaders while the OpenGL context is still current.
    meshes.clear();
    shaders.clear();
}
