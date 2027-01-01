/** @file SceneCheck.cpp Scene and Lua syntax checks behind imhotep-scene-inspect --check. */
#include "mcp/SceneCheck.h"

#include "systems/DataTables.h"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>

extern "C"
{
#include <lauxlib.h>
#include <lua.h>
}

namespace fs = std::filesystem;

namespace
{
    bool ReadScript(const fs::path &path, std::string &source)
    {
        std::ifstream file(path, std::ios::binary);
        source.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        return fs::is_regular_file(path) && !file.bad();
    }

    /// Parse without executing; on failure sets line and message from Lua's "chunk:line: message".
    bool ParseLua(const std::string &source, int &line, std::string &message)
    {
        const std::unique_ptr<lua_State, decltype(&lua_close)> lua(luaL_newstate(), &lua_close);
        if (luaL_loadbufferx(lua.get(), source.data(), source.size(), "=lua", "t") == LUA_OK)
        {
            return true;
        }
        message = lua_tostring(lua.get(), -1);
        const std::string prefix = "lua:";
        const auto lineEnd = message.find(": ", prefix.size());
        if (message.compare(0, prefix.size(), prefix) == 0 && lineEnd != std::string::npos)
        {
            line = std::atoi(message.c_str() + prefix.size());
            message = message.substr(lineEnd + 2);
        }
        return false;
    }

    /// Where a game that has its own folder keeps its data tables
    std::string FindTablesFolder(const ResourceFolders &resources)
    {
        try
        {
            return YAML::LoadFile(resources.Find(ResourceFolders::GameConfig))["game"]["tablesPath"].as<std::string>(DataTables::Folder);
        }
        catch (const YAML::Exception &)
        {
            return DataTables::Folder;
        }
    }

    /// True if name appears in source as a whole word.
    bool MentionsWord(const std::string &source, const std::string &name)
    {
        const auto isWord = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
        for (auto at = source.find(name); at != std::string::npos; at = source.find(name, at + 1))
        {
            const auto end = at + name.size();
            if ((at == 0 || !isWord(source[at - 1])) && (end == source.size() || !isWord(source[end])))
            {
                return true;
            }
        }
        return false;
    }
}

std::vector<SceneProblem> CheckScene(const ResourceFolders &resources, const std::string &scenePath)
{
    const std::string sceneFile = resources.Find(scenePath);
    SceneDocument document;
    if (!document.Load(sceneFile))
    {
        return {{document.GetErrorLine(), "", document.GetError(), ""}};
    }
    auto problems = document.FindProblems(resources);

    std::set<std::string> parsed;
    const auto checkScript = [&](const std::string &script, const std::string &object, int line)
    {
        std::string source;
        if (!ReadScript(resources.Find(script), source))
        {
            return; // Missing files are already reported by FindProblems.
        }
        int errorLine = 0;
        std::string message;
        if (parsed.insert(script).second && !ParseLua(source, errorLine, message))
        {
            problems.push_back({errorLine, object, "Lua syntax error: " + message, script});
        }
        if (!object.empty() && !MentionsWord(source, object))
        {
            problems.push_back({line, object,
                                "'" + script + "' never mentions '" + object +
                                    "'; a LuaScript must define a global table named after its object.", ""});
        }
    };
    const YAML::Node scene = YAML::LoadFile(sceneFile); // Snapshot() would lose the line numbers.
    for (const auto &script : scene["scripts"])
    {
        checkScript(script.as<std::string>(), "", 0);
    }
    for (const auto &object : scene["scene"]["objects"])
    {
        for (const auto &component : object["components"])
        {
            if (component["type"].as<std::string>() == "LuaScript" && component["script"] && component["script"].IsScalar())
            {
                checkScript(component["script"].as<std::string>(), object["name"].as<std::string>(),
                            component["script"].Mark().line + 1);
            }
        }
    }
    const DataTables tables = DataTables::Load(resources, FindTablesFolder(resources));
    for (const TableMistake &mistake : tables.GetMistakes())
    {
        problems.push_back({mistake.line, mistake.Where(), mistake.text, mistake.file});
    }
    return problems;
}
