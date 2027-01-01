/** @file LiveValues.cpp Reads and changes the values of an object in a running game. */
#include "systems/LiveValues.h"

#include "controllers/Registry.h"
#include "systems/HierarchySystem.h"
#include "systems/SceneTransform.h"
#include "systems/ScriptFields.h"
#include "util/Logger.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
    constexpr const char *kAxes[] = {"x", "y", "z"};

    std::optional<float> ToNumber(const std::string &text)
    {
        char *end = nullptr;
        const float number = std::strtof(text.c_str(), &end);
        const bool whole = end != text.c_str() && *end == '\0';
        return whole && std::isfinite(number) ? std::optional<float>(number) : std::nullopt;
    }

    /// Three decimals, because the rest of a float is noise.
    LiveValue Rounded(float value)
    {
        char text[64];
        std::snprintf(text, sizeof(text), "%.10g", std::round(value * 1000.0) / 1000.0 + 0.0);
        return {text[0] == '-' && std::strtod(text, nullptr) == 0.0 ? "0" : text, LiveValue::Kind::Number};
    }

    std::string PlaceKey(const char *group, int axis)
    {
        return std::string(LiveValues::Place) + group + "." + kAxes[axis];
    }

    bool IsOffered(const std::string &name)
    {
        return !name.empty() && name[0] != '_' && name.find_first_of(".=\n") == std::string::npos;
    }

    /// Adds the fields of a table that are text, numbers or switches, and with @p deeper those of the tables in it.
    void Collect(const sol::table &table, const std::string &prefix, bool deeper, LiveValues::List &values)
    {
        for (const auto &[name, value] : table)
        {
            if (name.get_type() != sol::type::string || !IsOffered(name.as<std::string>()))
            {
                continue;
            }
            const std::string key = prefix + name.as<std::string>();
            switch (value.get_type())
            {
            case sol::type::string:
                values[key] = {ScriptFields::TextOf(value), LiveValue::Kind::Text};
                break;
            case sol::type::number:
                values[key] = {ScriptFields::TextOf(value), LiveValue::Kind::Number};
                break;
            case sol::type::boolean:
                values[key] = {ScriptFields::TextOf(value), LiveValue::Kind::Switch};
                break;
            case sol::type::table:
                if (deeper && name.as<std::string>() != "controls")
                {
                    Collect(value.as<sol::table>(), key + ".", false, values);
                }
                break;
            default:
                break;
            }
        }
    }

    const ScriptComponent *FindScript(EntityID entity)
    {
        Registry &registry = Registry::GetInstance();
        if (!registry.HasComponent<ScriptComponent>(entity))
        {
            return nullptr;
        }
        const ScriptComponent &script = registry.GetComponent<ScriptComponent>(entity);
        return script.Type == ScriptType::Lua ? &script : nullptr;
    }

    bool SetPlace(EntityID entity, const std::string &key, float number)
    {
        Transform &transform = Registry::GetInstance().GetComponent<Transform>(entity);
        for (int axis = 0; axis < 3; ++axis)
        {
            if (key == PlaceKey("pos", axis))
            {
                transform.Pos[axis] = number;
            }
            else if (key == PlaceKey("scale", axis))
            {
                transform.Scale[axis] = number;
            }
            else if (key == PlaceKey("rotation", axis))
            {
                glm::vec3 degrees = SceneTransform::ToDegrees(transform.Rotation);
                degrees[axis] = number;
                transform.Rotation = SceneTransform::FromDegrees(degrees);
            }
        }
        HierarchySystem::Update(); // What hangs on it follows, also while the game is paused.
        return true;
    }

    bool SetField(const ScriptComponent &script, const std::string &key, const std::string &text)
    {
        const sol::table table = script.LuaClass;
        ScriptFields::SetAuthored(table, key, text);
        const sol::object preview = table["editorPreview"];
        const sol::object ready = table["ready"];
        if (preview.is<bool>() && preview.as<bool>() && ready.get_type() == sol::type::function)
        {
            const auto result = ready.as<sol::protected_function>()(table);
            if (!result.valid())
            {
                const sol::error error = result;
                LOG_ERROR("Lua script error in {} after {} changed: {}", script.Name, key, std::string(error.what()));
            }
        }
        return true;
    }
}

std::optional<LiveValues::List> LiveValues::Read(const std::string &object)
{
    Registry &registry = Registry::GetInstance();
    const EntityID entity = registry.GetEntityByName(object);
    if (entity == ENTITY_NULL)
    {
        return std::nullopt;
    }
    List values;
    if (registry.HasComponent<Transform>(entity))
    {
        const Transform &transform = registry.GetComponent<Transform>(entity);
        const glm::vec3 degrees = SceneTransform::ToDegrees(transform.Rotation);
        for (int axis = 0; axis < 3; ++axis)
        {
            values[PlaceKey("pos", axis)] = Rounded(transform.Pos[axis]);
            values[PlaceKey("rotation", axis)] = Rounded(degrees[axis]);
            values[PlaceKey("scale", axis)] = Rounded(transform.Scale[axis]);
        }
    }
    if (const ScriptComponent *script = FindScript(entity))
    {
        Collect(script->LuaClass, Script, true, values);
        const sol::table used = ScriptFields::GetUsed(script->LuaClass);
        if (used != script->LuaClass)
        {
            Collect(used, Script, true, values);
        }
    }
    return values;
}

bool LiveValues::Set(const std::string &object, const std::string &key, const std::string &text)
{
    const auto values = Read(object);
    const auto before = values ? values->find(key) : List::const_iterator();
    if (!values || before == values->end())
    {
        return false;
    }
    const auto number = ToNumber(text);
    if ((before->second.kind == LiveValue::Kind::Number && !number) ||
        (before->second.kind == LiveValue::Kind::Switch && text != "true" && text != "false"))
    {
        return false;
    }
    const EntityID entity = Registry::GetInstance().GetEntityByName(object);
    if (key.rfind(Place, 0) == 0)
    {
        return SetPlace(entity, key, *number);
    }
    return SetField(*FindScript(entity), key.substr(std::string(Script).size()), text);
}
