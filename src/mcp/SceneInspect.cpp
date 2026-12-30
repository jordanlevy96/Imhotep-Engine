/**
 * @file SceneInspect.cpp
 * @brief Validate and print one saved authored scene for the local MCP server, or check it.
 *
 * Program contract: accepts a project root and relative scene path, writes YAML to stdout,
 * and reports validation or path errors to stderr with a nonzero exit code.
 *
 * With --check <resource-root> <scene-path> [<game-folder>], where a game with its own folder has its files in both, it prints one "file:line: object: message" line per
 * problem and exits 1, or an OK line and exits 0. No Lua runs.
 */
#include "mcp/SceneCheck.h"

#include <filesystem>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

namespace
{
    int PrintCheck(const ResourceFolders &resources, const std::string &scene)
    {
        const auto problems = CheckScene(resources, scene);
        for (const auto &problem : problems)
        {
            std::cout << (problem.file.empty() ? scene : problem.file) << ':';
            if (problem.line > 0)
            {
                std::cout << problem.line << ':';
            }
            std::cout << ' ' << (problem.object.empty() ? "" : problem.object + ": ") << problem.message << '\n';
        }
        std::cout << scene << ": "
                  << (problems.empty() ? "OK" : std::to_string(problems.size()) + (problems.size() == 1 ? " problem" : " problems"))
                  << '\n';
        return problems.empty() ? 0 : 1;
    }
}

int main(int argc, char **argv)
{
    const bool check = (argc == 4 || argc == 5) && std::string(argv[1]) == "--check";
    if (argc != 3 && !check)
    {
        std::cerr << "usage: imhotep-scene-inspect <project-root> <scene-path>\n"
                     "       imhotep-scene-inspect --check <resource-root> <scene-path> [<game-folder>]\n";
        return 2;
    }
    const std::string game = argc == 5 ? argv[4] : "";
    if (check)
    {
        ++argv; // The same <root> <scene> pair follows, with res/ as the root.
    }

    const char *rootName = check ? "resource" : "project";
    std::error_code error;
    const fs::path root = fs::canonical(argv[1], error);
    if (error || !fs::is_directory(root))
    {
        std::cerr << "invalid " << rootName << " root\n";
        return 2;
    }
    const fs::path requested(argv[2]);
    if (requested.empty() || requested.is_absolute())
    {
        std::cerr << "scene path must be relative to " << rootName << " root\n";
        return 2;
    }
    if (check)
    {
        const ResourceFolders resources(game, root.generic_string());
        const std::string name = resources.NameOf(resources.Find(requested.generic_string()));
        if (name.empty())
        {
            std::cerr << "scene path is missing or outside resource root\n";
            return 2;
        }
        return PrintCheck(resources, name);
    }
    const fs::path scene = fs::canonical(root / requested, error);
    if (error || !fs::is_regular_file(scene) || scene.lexically_relative(root).empty() ||
        *scene.lexically_relative(root).begin() == "..")
    {
        std::cerr << "scene path is missing or outside " << rootName << " root\n";
        return 2;
    }
    SceneDocument document;
    if (!document.Load(scene.string()))
    {
        std::cerr << document.GetError() << '\n';
        return 1;
    }
    YAML::Emitter output;
    output << document.Snapshot();
    if (!output.good())
    {
        std::cerr << output.GetLastError() << '\n';
        return 1;
    }
    std::cout << output.c_str() << '\n';
    return 0;
}
