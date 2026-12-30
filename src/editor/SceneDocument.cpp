/** @file SceneDocument.cpp Authored YAML scene validation and persistence. */
#include "editor/SceneDocument.h"
#include "systems/SceneCamera.h"
#include "systems/SceneEnvironment.h"
#include "systems/SpriteSettings.h"
#include "util/YamlText.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <cstdlib>
#include <cctype>
#include <set>
#include <limits>
#include <algorithm>

bool SceneDocument::FailLoad(const YAML::Node &where, const std::string &message)
{
    m_error = message;
    m_errorLine = where.Mark().line + 1;
    return false;
}

bool SceneDocument::Load(const std::string &path)
{
    try
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            throw YAML::BadFile(path);
        }
        const auto source = std::make_shared<const std::string>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        YAML::Node scene = YAML::Load(*source);
        const YAML::Node objects = scene["scene"]["objects"];
        if (!scene.IsMap() || !objects.IsSequence())
        {
            return FailLoad(scene, "Scene must contain a scene.objects sequence");
        }
        if (scene["scripts"])
        {
            if (!scene["scripts"].IsSequence())
            {
                return FailLoad(scene["scripts"], "Scene scripts must be a sequence.");
            }
            for (const auto &script : scene["scripts"])
            {
                if (!script.IsScalar())
                {
                    return FailLoad(script, "Scene module paths must be strings.");
                }
            }
        }
        if (scene["capabilities"])
        {
            if (!scene["capabilities"].IsMap())
            {
                return FailLoad(scene["capabilities"], "Scene capabilities must be a map.");
            }
            for (const auto &capability : scene["capabilities"])
            {
                capability.first.as<std::string>();
                capability.second.as<bool>();
            }
        }
        if (scene["strict"])
        {
            scene["strict"].as<bool>();
        }
        std::set<std::string> names;
        for (const auto &object : objects)
        {
            if (!object.IsMap() || !object["name"] || !object["name"].IsScalar())
            {
                return FailLoad(object, "Every object needs a name");
            }
            const auto name = object["name"].as<std::string>();
            if (name.empty() || !names.insert(name).second)
            {
                return FailLoad(object, "Authored object names must be nonempty and unique");
            }
            if (object["transform"] && (!object["transform"].IsMap() ||
                (object["transform"]["pos"] && !object["transform"]["pos"].IsMap())))
            {
                return FailLoad(object["transform"], "Object transform must be a map");
            }
            const auto components = object["components"];
            if (components && !components.IsSequence())
            {
                return FailLoad(components, "Object components must be a sequence.");
            }
            for (const auto &component : components)
            {
                if (!component.IsMap() || !component["type"] || !component["type"].IsScalar())
                {
                    return FailLoad(component, "Component entries must be maps with a type.");
                }
            }
        }
        for (const auto &object : objects)
        {
            const auto transform = object["transform"];
            if (!transform)
            {
                continue;
            }
            for (const char *group : {"pos", "rotation", "scale", "color"})
            {
                const auto values = transform[group];
                if (!values)
                {
                    continue;
                }
                if (!values.IsMap())
                {
                    return FailLoad(values, "Transform values must be maps");
                }
                const std::vector<std::string> axes = std::string(group) == "color" ?
                    std::vector<std::string>{"r", "g", "b", "a"} : std::vector<std::string>{"x", "y", "z"};
                for (const auto &axis : axes)
                {
                    if (values[axis] && !std::isfinite(values[axis].as<float>()))
                    {
                        return FailLoad(values[axis], "Transform values must be finite floats");
                    }
                }
            }
        }
        m_scene = scene;
        m_source = source;
        m_loaded = true;
        m_dirty = false;
        m_error.clear();
        m_errorLine = 0;
        return true;
    }
    catch (const YAML::Exception &error)
    {
        m_error = error.what();
        m_errorLine = error.mark.line + 1;
        return false;
    }
}

bool SceneDocument::SetPosition(const std::string &objectName, double x, double y, double z)
{
    return SetTransformVector(objectName, "pos", x, y, z);
}

bool SceneDocument::SetScale(const std::string &objectName, double x, double y, double z)
{
    return SetTransformVector(objectName, "scale", x, y, z);
}

bool SceneDocument::SetRotation(const std::string &objectName, double x, double y, double z)
{
    return SetTransformVector(objectName, "rotation", x, y, z);
}

bool SceneDocument::SetTransformVector(const std::string &objectName, const std::string &group, double x, double y, double z)
{
    if (!m_loaded || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
        std::abs(x) > std::numeric_limits<float>::max() ||
        std::abs(y) > std::numeric_limits<float>::max() ||
        std::abs(z) > std::numeric_limits<float>::max())
    {
        m_error = "A loaded scene and finite coordinates are required";
        return false;
    }
    for (auto object : m_scene["scene"]["objects"])
    {
        if (object["name"].as<std::string>() == objectName)
        {
            const auto position = object["transform"][group];
            if (position && position["x"] && position["y"] && position["z"] &&
                position["x"].as<double>() == x && position["y"].as<double>() == y && position["z"].as<double>() == z)
            {
                m_error.clear();
                return true;
            }
            // Replace only the numbers that differ, so that a 1.0 next to an edited value isn't saved as 1.
            const std::pair<const char *, double> values[] = {{"x", x}, {"y", y}, {"z", z}};
            for (const auto &[axis, value] : values)
            {
                if (!position || !position[axis] || position[axis].as<double>() != value)
                {
                    object["transform"][group][axis] = value;
                }
            }
            m_dirty = true;
            m_error.clear();
            return true;
        }
    }
    m_error = "Authored object not found: " + objectName;
    return false;
}

bool SceneDocument::Save(const std::string &path)
{
    if (!m_loaded)
    {
        m_error = "No scene is loaded";
        return false;
    }
    // Reserve a private sibling directory so concurrent saves cannot share a temporary file.
    const std::filesystem::path destination(path);
    const auto temporaryDirectory = destination.string() + ".imhotep-save";
    std::error_code error;
    if (!std::filesystem::create_directory(temporaryDirectory, error))
    {
        m_error = "Cannot reserve scene save directory: " + temporaryDirectory;
        return false;
    }
    const auto temporaryFile = std::filesystem::path(temporaryDirectory) / "scene.yaml";
    bool saved = false;
    try
    {
        // Change only what was edited in the text of the file that was opened. A new scene has none, and some
        // edits can't be made that way; then the whole file is written, without comments.
        auto text = m_source ? YamlText::Update(*m_source, m_scene) : std::nullopt;
        YAML::Emitter output;
        if (!text)
        {
            output << m_scene;
            text = std::string(output.c_str()) + '\n';
        }
        if (!output.good())
        {
            m_error = output.GetLastError();
        }
        else
        {
            std::ofstream file(temporaryFile, std::ios::binary);
            file << *text;
            file.close();
            if (!file)
            {
                m_error = "Cannot write scene file";
            }
            else
            {
                std::filesystem::rename(temporaryFile, destination, error);
                saved = !error;
                if (error)
                {
                    m_error = "Cannot replace scene file: " + error.message();
                }
            }
        }
    }
    catch (const std::exception &exception)
    {
        m_error = exception.what();
    }
    std::filesystem::remove(temporaryFile, error);
    std::filesystem::remove(temporaryDirectory, error);
    if (saved)
    {
        m_dirty = false;
        m_error.clear();
    }
    return saved;
}

namespace
{
    const char *const kObjectNameRule =
        "Open a scene and use an object name containing letters, digits or underscores, starting with a letter or underscore.";

    bool IsObjectName(const std::string &name)
    {
        if (name.empty() || !(std::isalpha(static_cast<unsigned char>(name[0])) || name[0] == '_'))
        {
            return false;
        }
        for (unsigned char character : name)
        {
            if (!(std::isalnum(character) || character == '_'))
            {
                return false;
            }
        }
        return true;
    }
}

bool SceneDocument::IsResourceFile(const std::string &root, const std::string &relative, const std::string &extension)
{
    namespace fs = std::filesystem;
    const fs::path path(relative);
    if (root.empty() || relative.empty() || path.is_absolute() || path.extension() != extension)
    {
        return false;
    }
    std::error_code error;
    const auto base = fs::canonical(root, error);
    if (error)
    {
        return false;
    }
    const auto resolved = fs::canonical(base / path, error);
    if (error || !fs::is_regular_file(resolved, error) || error)
    {
        return false;
    }
    const auto within = resolved.lexically_relative(base);
    return !within.empty() && *within.begin() != "..";
}

SceneDocument::SceneDocument(SceneDocument &&other) noexcept
    : m_scene(other.m_scene), m_source(std::move(other.m_source)), m_loaded(other.m_loaded), m_dirty(other.m_dirty), m_error(std::move(other.m_error))
{
    other.m_scene.reset();
    other.m_loaded = false;
    other.m_dirty = false;
}

SceneDocument &SceneDocument::operator=(SceneDocument &&other) noexcept
{
    if (this != &other)
    {
        m_scene.reset(other.m_scene);
        m_source = std::move(other.m_source);
        m_loaded = other.m_loaded;
        m_dirty = other.m_dirty;
        m_error = std::move(other.m_error);
        other.m_scene.reset();
        other.m_loaded = false;
        other.m_dirty = false;
    }
    return *this;
}

SceneDocument SceneDocument::Clone() const
{
    SceneDocument copy;
    copy.m_scene = YAML::Clone(m_scene);
    copy.m_source = m_source;
    copy.m_loaded = m_loaded;
    copy.m_dirty = m_dirty;
    copy.m_error = m_error;
    return copy;
}

bool SceneDocument::Create(const std::string &name)
{
    if (!IsObjectName(name))
    {
        m_error = "Scene name must start with a letter or underscore and contain letters, digits or underscores.";
        return false;
    }
    YAML::Node scene;
    scene["name"] = name;
    scene["scene"]["objects"] = YAML::Node(YAML::NodeType::Sequence);
    m_scene = scene;
    m_source.reset();
    m_loaded = true;
    m_dirty = true;
    m_error.clear();
    return true;
}

bool SceneDocument::AddObject(const std::string &name)
{
    if (!m_loaded || !IsObjectName(name))
    {
        m_error = kObjectNameRule;
        return false;
    }
    for (const auto &object : m_scene["scene"]["objects"])
    {
        if (object["name"].as<std::string>() == name)
        {
            m_error = "An object named '" + name + "' already exists.";
            return false;
        }
    }
    YAML::Node object;
    object["name"] = name;
    for (const char *axis : {"x", "y", "z"})
    {
        object["transform"]["pos"][axis] = 0.0;
    }
    m_scene["scene"]["objects"].push_back(object);
    m_dirty = true;
    m_error.clear();
    return true;
}

bool SceneDocument::AssignComponent(const std::string &name, const YAML::Node &fields)
{
    if (!m_loaded)
    {
        m_error = "No scene is open.";
        return false;
    }
    // Work on an independent tree; validation failure must not mutate the document.
    auto candidate = YAML::Clone(m_scene);
    for (auto object : candidate["scene"]["objects"])
    {
        if (object["name"].as<std::string>() != name)
        {
            continue;
        }
        auto components = object["components"];
        if (components && !components.IsSequence())
        {
            m_error = "Object components must be a sequence.";
            return false;
        }
        YAML::Node target;
        size_t matches = 0;
        const auto type = fields["type"].as<std::string>();
        for (auto component : components)
        {
            if (!component.IsMap() || !component["type"].IsScalar())
            {
                m_error = "Existing component entries must be maps with a type.";
                return false;
            }
            const auto existingType = component["type"].as<std::string>();
            if (type == "RenderComponent" && existingType == "Lighting")
            {
                m_error = "This object already has a Lighting component that owns its mesh and shader.";
                return false;
            }
            if (type == "Lighting" && existingType == "RenderComponent")
            {
                m_error = "This object already has a RenderComponent; remove it before adding Lighting, which owns the mesh and shader.";
                return false;
            }
            if (existingType == type)
            {
                target.reset(component);
                ++matches;
            }
        }
        if (matches > 1)
        {
            m_error = "Object has duplicate components of this type; assignment is ambiguous.";
            return false;
        }
        if (matches == 0)
        {
            target = YAML::Node(YAML::NodeType::Map);
            object["components"].push_back(target);
        }
        for (const auto &field : fields)
        {
            const auto key = field.first.as<std::string>();
            if (field.second.IsNull())
            {
                target.remove(key);
            }
            else
            {
                target[key] = YAML::Clone(field.second);
            }
        }
        if (YAML::Dump(m_scene) != YAML::Dump(candidate))
        {
            m_scene = candidate;
            m_dirty = true;
        }
        m_error.clear();
        return true;
    }
    m_error = "Authored object not found: " + name;
    return false;
}

bool SceneDocument::AssignRenderComponent(const std::string &name, const std::string &resourceRoot,
                                          const std::string &shader, const std::string &model)
{
    if (resourceRoot.empty() || !IsResourceFile(resourceRoot + "/shaders", shader, ".shader") ||
        !IsResourceFile(resourceRoot + "/models", model, ".obj"))
    {
        m_error = "Choose an existing .shader and .obj inside the resource shader/model directories.";
        return false;
    }
    YAML::Node fields;
    fields["type"] = "RenderComponent";
    fields["shader"] = std::filesystem::path(shader).lexically_normal().generic_string();
    fields["model"] = std::filesystem::path(model).lexically_normal().generic_string();
    return AssignComponent(name, fields);
}

bool SceneDocument::AssignLuaScript(const std::string &name, const std::string &resourceRoot,
                                    const std::string &script, const std::string &shader, const std::string &model)
{
    if (!IsObjectName(name) || std::filesystem::path(script).stem() != name)
    {
        m_error = "Lua attachment requires the object name to match the script filename. The script must expose that global table; no automatic rename is performed.";
        return false;
    }
    if (!IsResourceFile(resourceRoot, script, ".lua") ||
        (!shader.empty() && !IsResourceFile(resourceRoot + "/shaders", shader, ".shader")) ||
        (!model.empty() && !IsResourceFile(resourceRoot + "/models", model, ".obj")))
    {
        m_error = "Lua script and optional shader/model must reference existing project resources.";
        return false;
    }
    YAML::Node fields;
    fields["type"] = "LuaScript";
    fields["script"] = std::filesystem::path(script).lexically_normal().generic_string();
    if (!shader.empty())
    {
        fields["shader"] = std::filesystem::path(shader).lexically_normal().generic_string();
    }
    if (!model.empty())
    {
        fields["model"] = std::filesystem::path(model).lexically_normal().generic_string();
    }
    return AssignComponent(name, fields);
}

bool SceneDocument::SetModules(const std::string &resourceRoot, const std::vector<std::string> &scripts)
{
    if (!m_loaded)
    {
        m_error = "No scene is open.";
        return false;
    }
    YAML::Node modules(YAML::NodeType::Sequence);
    std::set<std::string> unique;
    for (const auto &script : scripts)
    {
        const auto normalized = std::filesystem::path(script).lexically_normal().generic_string();
        if (!IsResourceFile(resourceRoot, normalized, ".lua") || !unique.insert(normalized).second)
        {
            m_error = "Scene modules must be unique existing .lua files inside the resource directory.";
            return false;
        }
        modules.push_back(normalized);
    }
    if (YAML::Dump(m_scene["scripts"]) != YAML::Dump(modules))
    {
        m_scene["scripts"] = modules;
        m_dirty = true;
    }
    m_error.clear();
    return true;
}

bool SceneDocument::SetCapability(const std::string &name, bool enabled)
{
    if (!m_loaded || (name != "ui" && name != "input"))
    {
        m_error = "Choose the ui or input capability on an open scene.";
        return false;
    }
    if (m_scene["capabilities"] && !m_scene["capabilities"].IsMap())
    {
        m_error = "Scene capabilities must be a map.";
        return false;
    }
    const auto existing = m_scene["capabilities"][name];
    if (!existing || existing.as<bool>() != enabled)
    {
        m_scene["capabilities"][name] = enabled;
        m_dirty = true;
    }
    m_error.clear();
    return true;
}

bool SceneDocument::SetStrictMode(bool enabled)
{
    if (!m_loaded)
    {
        m_error = "No scene is open.";
        return false;
    }
    if (!m_scene["strict"] || m_scene["strict"].as<bool>() != enabled)
    {
        m_scene["strict"] = enabled;
        m_dirty = true;
    }
    m_error.clear();
    return true;
}

std::optional<std::string> SceneDocument::GetScriptField(const std::string &objectName, const std::string &key) const
{
    if (!m_loaded)
    {
        return std::nullopt;
    }
    for (const auto &object : m_scene["scene"]["objects"])
    {
        if (object["name"].as<std::string>() != objectName)
        {
            continue;
        }
        for (const auto &component : object["components"])
        {
            if (component["type"].as<std::string>("") == "LuaScript" && component[key] && component[key].IsScalar())
            {
                return component[key].as<std::string>();
            }
        }
    }
    return std::nullopt;
}

namespace
{
    /// Path-valued component fields; each is normalized and checked against its resource directory.
    struct ResourceField
    {
        const char *key;
        const char *directory;
        const char *extension;
    };
    const ResourceField kResourceFields[] = {
        {"shader", "/shaders", ".shader"},
        {"model", "/models", ".obj"},
        {"script", "", ".lua"},
    };

    /// Returns the index of the named object, or -1.
    long FindObjectIndex(const YAML::Node &scene, const std::string &name)
    {
        long index = 0;
        for (const auto &object : scene["scene"]["objects"])
        {
            if (object["name"].as<std::string>() == name)
            {
                return index;
            }
            ++index;
        }
        return -1;
    }
}

const std::vector<std::string> &SceneDocument::AuthorableComponentTypes()
{
    static const std::vector<std::string> types = {"RenderComponent", "Sprite", "LuaScript", "Lighting"};
    return types;
}

const std::vector<std::string> &SceneDocument::PictureExtensions()
{
    static const std::vector<std::string> extensions = {".png", ".jpg", ".jpeg"};
    return extensions;
}

bool SceneDocument::RemoveObject(const std::string &name)
{
    if (!m_loaded)
    {
        m_error = "No scene is open.";
        return false;
    }
    if (FindObjectIndex(m_scene, name) < 0)
    {
        m_error = "Authored object not found: " + name;
        return false;
    }
    YAML::Node kept(YAML::NodeType::Sequence);
    for (const auto &object : m_scene["scene"]["objects"])
    {
        const auto objectName = object["name"].as<std::string>();
        for (const auto &component : object["components"])
        {
            if (objectName != name && component["type"].as<std::string>("") == "Lighting" &&
                component["light"].as<std::string>("") == name)
            {
                m_error = "'" + objectName + "' uses '" + name + "' as its light; change or remove that Lighting component first.";
                return false;
            }
        }
        if (objectName != name)
        {
            kept.push_back(object);
        }
    }
    m_scene["scene"]["objects"] = kept;
    m_dirty = true;
    m_error.clear();
    return true;
}

bool SceneDocument::RenameObject(const std::string &name, const std::string &newName)
{
    if (!m_loaded || !IsObjectName(newName))
    {
        m_error = kObjectNameRule;
        return false;
    }
    const long index = FindObjectIndex(m_scene, name);
    if (index < 0)
    {
        m_error = "Authored object not found: " + name;
        return false;
    }
    if (name == newName)
    {
        m_error.clear();
        return true;
    }
    if (FindObjectIndex(m_scene, newName) >= 0)
    {
        m_error = "An object named '" + newName + "' already exists.";
        return false;
    }
    auto renamed = m_scene["scene"]["objects"][static_cast<std::size_t>(index)];
    for (const auto &component : renamed["components"])
    {
        const auto type = component["type"].as<std::string>("");
        const std::filesystem::path script = component["script"].as<std::string>("");
        if (type == "PythonScript" || (type == "LuaScript" && script.stem() != newName))
        {
            m_error = "'" + name + "' runs the script " + script.filename().string() +
                      ", and an object and its script share one name, so it can't be renamed here.";
            return false;
        }
    }
    renamed["name"] = newName;
    for (auto object : m_scene["scene"]["objects"])
    {
        for (auto component : object["components"])
        {
            if (component["type"].as<std::string>("") == "Lighting" && component["light"].as<std::string>("") == name)
            {
                component["light"] = newName;
            }
        }
    }
    m_dirty = true;
    m_error.clear();
    return true;
}

std::vector<SceneProblem> SceneDocument::ComponentProblems(const std::string &objectName,
                                                           const std::string &resourceRoot,
                                                           const YAML::Node &component) const
{
    // Only the fields the runtime reads are checked; other authored fields are preserved as they are.
    std::vector<SceneProblem> problems;
    const auto report = [&](const YAML::Node &where, const std::string &message)
    {
        problems.push_back({where.Mark().line + 1, objectName, message, ""});
    };
    const auto type = component["type"].as<std::string>();
    if (type == "Sprite")
    {
        try
        {
            const auto picture = SpriteSettings::Read(component).picture;
            const auto &kinds = PictureExtensions();
            if (std::none_of(kinds.begin(), kinds.end(), [&](const auto &kind) { return IsResourceFile(resourceRoot, picture, kind); }))
            {
                report(component["picture"], "'picture' must be an existing .png or .jpg file inside the resource directory; '" +
                                                 picture + "' is not.");
            }
        }
        catch (const YAML::Exception &error)
        {
            problems.push_back({error.mark.line + 1, objectName, error.msg + ".", ""});
        }
        return problems;
    }
    std::vector<std::string> required;
    if (type == "RenderComponent")
    {
        required = {"shader", "model"};
    }
    else if (type == "LuaScript")
    {
        required = {"script"};
    }
    else if (type == "Lighting")
    {
        required = {"shader", "model", "light"};
    }
    for (const auto &key : required)
    {
        if (!component[key] || !component[key].IsScalar())
        {
            report(component, type + " requires a '" + key + "' field.");
        }
    }
    for (const auto &field : kResourceFields)
    {
        const YAML::Node value = component[field.key];
        const bool missing = std::find(required.begin(), required.end(), field.key) != required.end() &&
                             (!value || !value.IsScalar());
        if (!value || missing)
        {
            continue; // Optional and absent, or already reported above.
        }
        const auto path = value.IsScalar() ? value.as<std::string>() : std::string();
        if (!IsResourceFile(resourceRoot + field.directory, path, field.extension))
        {
            report(value, std::string("'") + field.key + "' must be an existing " + field.extension +
                              " file inside the resource" +
                              (field.directory[0] ? std::string(" ") + (field.directory + 1) : std::string()) +
                              " directory; '" + path + "' is not.");
        }
    }
    if (type == "Lighting" && component["light"] && component["light"].IsScalar())
    {
        const auto light = component["light"].as<std::string>();
        const long lightIndex = FindObjectIndex(m_scene, light);
        if (light == objectName || lightIndex < 0 || lightIndex > FindObjectIndex(m_scene, objectName))
        {
            report(component["light"], "Lighting 'light' must name another object listed earlier in the scene; '" +
                                           light + "' is not.");
        }
    }
    return problems;
}

bool SceneDocument::ValidateComponent(const std::string &objectName, const std::string &resourceRoot,
                                      const YAML::Node &component)
{
    const auto problems = ComponentProblems(objectName, resourceRoot, component);
    if (!problems.empty())
    {
        m_error = problems.front().message;
        return false;
    }
    if (component["type"].as<std::string>() == "LuaScript" &&
        std::filesystem::path(component["script"].as<std::string>()).stem() != objectName)
    {
        m_error = "Lua attachment requires the object name to match the script filename. The script must expose that global table; no automatic rename is performed.";
        return false;
    }
    return true;
}

std::vector<SceneProblem> SceneDocument::FindProblems(const std::string &resourceRoot) const
{
    std::vector<SceneProblem> problems;
    if (!m_loaded)
    {
        return problems;
    }
    for (const auto &script : m_scene["scripts"])
    {
        const auto path = script.as<std::string>();
        if (!IsResourceFile(resourceRoot, path, ".lua"))
        {
            problems.push_back({script.Mark().line + 1, "",
                                "'scripts' entries must be existing .lua files inside the resource directory; '" + path + "' is not.", ""});
        }
    }
    for (const auto &read : {+[](const YAML::Node &scene) { SceneEnvironment::FromScene(scene); },
                             +[](const YAML::Node &scene) { SceneCamera::FromScene(scene); }})
    {
        try
        {
            read(m_scene);
        }
        catch (const YAML::Exception &error)
        {
            problems.push_back({error.mark.line + 1, "", error.msg + ".", ""});
        }
    }
    for (const auto &entry : m_scene["effects"])
    {
        // Its own list, so that an entry that can't be read (reported above) doesn't hide the others.
        std::vector<SceneEffect> effects;
        try
        {
            YAML::Node one;
            one["effects"].push_back(entry);
            effects = SceneEffect::ListFromScene(one);
        }
        catch (const YAML::Exception &)
        {
            continue;
        }
        for (const auto &problem : effects.front().FindProblems(resourceRoot))
        {
            const YAML::Node where = entry[problem.setting.empty() ? "effect" : problem.setting];
            problems.push_back({where.Mark().line + 1, "", problem.message + ".", ""});
        }
    }
    const auto &types = AuthorableComponentTypes();
    for (const auto &object : m_scene["scene"]["objects"])
    {
        const auto name = object["name"].as<std::string>();
        for (const auto &component : object["components"])
        {
            const auto type = component["type"].as<std::string>();
            if (type == "PythonScript")
            {
                continue; // Its script is a Python module name, not a resource path.
            }
            if (std::find(types.begin(), types.end(), type) == types.end())
            {
                problems.push_back({component.Mark().line + 1, name,
                                    "Unknown component type '" + type + "'; the game would ignore it.", ""});
                continue;
            }
            for (auto &problem : ComponentProblems(name, resourceRoot, component))
            {
                problems.push_back(std::move(problem));
            }
            if (type != "LuaScript")
            {
                continue;
            }
            for (const auto &field : component)
            {
                // The runtime hands every extra field to the script as a string.
                if (!field.second.IsScalar() && !field.second.IsNull())
                {
                    problems.push_back({field.second.Mark().line + 1, name,
                                        "LuaScript field '" + field.first.as<std::string>() + "' must be a single value.", ""});
                }
            }
        }
    }
    return problems;
}

bool SceneDocument::SetComponent(const std::string &name, const std::string &resourceRoot,
                                 const std::string &type, const YAML::Node &fields)
{
    const auto &types = AuthorableComponentTypes();
    if (!m_loaded)
    {
        m_error = "No scene is open.";
        return false;
    }
    if (std::find(types.begin(), types.end(), type) == types.end())
    {
        m_error = "Component type must be RenderComponent, Sprite, LuaScript or Lighting.";
        return false;
    }
    if (fields && !fields.IsNull() && !fields.IsMap())
    {
        m_error = "Component fields must be a map.";
        return false;
    }
    const long index = FindObjectIndex(m_scene, name);
    if (index < 0)
    {
        m_error = "Authored object not found: " + name;
        return false;
    }
    // Validate the component as it will be after the merge, before touching the document.
    YAML::Node merged(YAML::NodeType::Map);
    for (const auto &component : m_scene["scene"]["objects"][static_cast<std::size_t>(index)]["components"])
    {
        if (component.IsMap() && component["type"].as<std::string>("") == type)
        {
            merged.reset(YAML::Clone(component));
        }
    }
    YAML::Node normalized(YAML::NodeType::Map);
    normalized["type"] = type;
    merged["type"] = type;
    for (const auto &field : fields)
    {
        const auto key = field.first.as<std::string>();
        if (key.empty() || key == "type")
        {
            m_error = "Component field names must be nonempty and cannot be 'type'.";
            return false;
        }
        if (field.second.IsNull())
        {
            merged.remove(key);
            normalized[key] = YAML::Node();
            continue;
        }
        if (!field.second.IsScalar())
        {
            m_error = "Component field '" + key + "' must be a string, number or boolean.";
            return false;
        }
        YAML::Node value = YAML::Clone(field.second);
        for (const auto &resource : kResourceFields)
        {
            if (key == resource.key)
            {
                value = std::filesystem::path(field.second.as<std::string>()).lexically_normal().generic_string();
            }
        }
        merged[key] = value;
        normalized[key] = value;
    }
    if (!ValidateComponent(name, resourceRoot, merged))
    {
        return false;
    }
    return AssignComponent(name, normalized);
}

bool SceneDocument::RemoveComponent(const std::string &name, const std::string &type)
{
    if (!m_loaded)
    {
        m_error = "No scene is open.";
        return false;
    }
    const long index = FindObjectIndex(m_scene, name);
    if (index < 0)
    {
        m_error = "Authored object not found: " + name;
        return false;
    }
    auto object = m_scene["scene"]["objects"][static_cast<std::size_t>(index)];
    YAML::Node kept(YAML::NodeType::Sequence);
    size_t matches = 0;
    for (const auto &component : object["components"])
    {
        if (component.IsMap() && component["type"].as<std::string>("") == type)
        {
            ++matches;
        }
        else
        {
            kept.push_back(component);
        }
    }
    if (matches != 1)
    {
        m_error = matches == 0 ? "'" + name + "' has no " + type + " component."
                               : "'" + name + "' has duplicate " + type + " components; removal is ambiguous.";
        return false;
    }
    if (kept.size() == 0)
    {
        object.remove("components");
    }
    else
    {
        object["components"] = kept;
    }
    m_dirty = true;
    m_error.clear();
    return true;
}

bool SceneDocument::EditEffects(const std::function<bool(std::vector<YAML::Node> &)> &edit)
{
    if (!m_loaded)
    {
        m_error = "No scene is open.";
        return false;
    }
    try
    {
        auto candidate = YAML::Clone(m_scene);
        SceneEffect::ListFromScene(candidate); // Throws if the list is not one that can be edited.
        std::vector<YAML::Node> effects;
        if (auto environment = candidate["environment"]; environment && environment["glow"])
        {
            YAML::Node bloom;
            bloom["effect"] = SceneEffect::Bloom;
            for (const auto &field : environment["glow"])
            {
                bloom[field.first] = field.second;
            }
            effects.push_back(bloom);
            environment.remove("glow");
            if (environment.size() == 0)
            {
                candidate.remove("environment");
            }
        }
        for (const auto &entry : candidate["effects"])
        {
            effects.push_back(entry);
        }
        if (!edit(effects))
        {
            return false;
        }
        candidate.remove("effects");
        for (const auto &effect : effects)
        {
            candidate["effects"].push_back(effect);
        }
        SceneEffect::ListFromScene(candidate);
        if (YAML::Dump(m_scene) != YAML::Dump(candidate))
        {
            m_scene = candidate;
            m_dirty = true;
        }
        m_error.clear();
        return true;
    }
    catch (const YAML::Exception &error)
    {
        m_error = error.msg + ".";
        return false;
    }
}

bool SceneDocument::AddEffect(const std::string &resourceRoot, const std::string &name)
{
    return EditEffects([&](std::vector<YAML::Node> &effects)
    {
        if (const auto problems = SceneEffect{name, true, {}}.FindProblems(resourceRoot); !problems.empty())
        {
            m_error = problems.front().message + ".";
            return false;
        }
        YAML::Node effect;
        effect["effect"] = name;
        effects.push_back(effect);
        return true;
    });
}

bool SceneDocument::UseEffectPreset(const std::string &resourceRoot, const std::string &id, bool replace)
{
    return EditEffects([&](std::vector<YAML::Node> &effects)
    {
        const std::string file = EffectPreset::FileFor(resourceRoot, id);
        std::error_code error;
        if (id.empty() || id.find_first_of("/\\") != std::string::npos || !std::filesystem::is_regular_file(file, error))
        {
            m_error = "There is no effect preset '" + id + "'.";
            return false;
        }
        const YAML::Node preset = YAML::LoadFile(file);
        for (const SceneEffect &effect : SceneEffect::ListFromScene(preset))
        {
            if (const auto problems = effect.FindProblems(resourceRoot); !problems.empty())
            {
                m_error = "Preset " + id + ": " + problems.front().message + ".";
                return false;
            }
        }
        if (replace)
        {
            effects.clear();
        }
        for (const auto &effect : preset["effects"])
        {
            effects.push_back(effect);
        }
        return true;
    });
}

bool SceneDocument::RemoveEffect(size_t index)
{
    return EditEffects([&](std::vector<YAML::Node> &effects)
    {
        if (index >= effects.size())
        {
            m_error = "The scene has no effect at this place.";
            return false;
        }
        // Built anew: assigning one YAML::Node to another changes what it refers to, so erase() would mix up the list.
        std::vector<YAML::Node> others;
        for (size_t i = 0; i < effects.size(); ++i)
        {
            if (i != index)
            {
                others.push_back(effects[i]);
            }
        }
        effects = std::move(others);
        return true;
    });
}

bool SceneDocument::MoveEffect(size_t index, size_t to)
{
    return EditEffects([&](std::vector<YAML::Node> &effects)
    {
        if (index >= effects.size() || to >= effects.size())
        {
            m_error = "The scene has no effect at this place.";
            return false;
        }
        // Built anew, for the reason in RemoveEffect: insert() would assign nodes too.
        std::vector<YAML::Node> reordered;
        for (size_t i = 0; i < effects.size(); ++i)
        {
            if (i != index)
            {
                if (reordered.size() == to)
                {
                    reordered.push_back(effects[index]);
                }
                reordered.push_back(effects[i]);
            }
        }
        if (reordered.size() < effects.size())
        {
            reordered.push_back(effects[index]);
        }
        effects = std::move(reordered);
        return true;
    });
}

bool SceneDocument::SetEffect(const std::string &resourceRoot, size_t index, const YAML::Node &fields)
{
    return EditEffects([&](std::vector<YAML::Node> &effects)
    {
        if (index >= effects.size() || !fields.IsMap())
        {
            m_error = index >= effects.size() ? "The scene has no effect at this place." : "Effect settings must be a map.";
            return false;
        }
        YAML::Node effect = effects[index];
        SceneEffect asked{effect["effect"].as<std::string>(), true, {}};
        for (const auto &field : fields)
        {
            const auto key = field.first.as<std::string>();
            if (key.empty() || key == "effect")
            {
                m_error = "'" + key + "' is not a setting of an effect.";
                return false;
            }
            const bool on = key == "enabled" && field.second.IsScalar() && field.second.as<bool>(false);
            if (field.second.IsNull() || on)
            {
                effect.remove(key); // An effect in the list is on unless it says otherwise.
                continue;
            }
            effect[key] = YAML::Clone(field.second);
            if (key != "enabled")
            {
                asked.settings[key] = 0.0f; // Only the name matters here. ListFromScene() checks the value.
            }
        }
        const auto problems = asked.settings.empty() ? std::vector<SceneEffect::Problem>() : asked.FindProblems(resourceRoot);
        if (!problems.empty())
        {
            m_error = problems.front().message + ".";
            return false;
        }
        return true;
    });
}

bool SceneDocument::SetEnvironment(const std::map<std::string, std::optional<std::string>> &fields)
{
    if (!m_loaded)
    {
        m_error = "No scene is open.";
        return false;
    }
    const std::function<void(YAML::Node, const std::string &, const std::optional<std::string> &)> set =
        [&](YAML::Node map, const std::string &path, const std::optional<std::string> &value)
    {
        const size_t dot = path.find('.');
        const std::string name = path.substr(0, dot);
        if (dot == std::string::npos)
        {
            if (value)
            {
                map[name] = *value;
            }
            else
            {
                map.remove(name);
            }
            return;
        }
        YAML::Node inner = map[name];
        if (!inner || !inner.IsMap() || inner.size() == 0)
        {
            if (!value)
            {
                return;
            }
            map[name] = YAML::Node(YAML::NodeType::Map);
            inner.reset(map[name]);
        }
        set(inner, path.substr(dot + 1), value);
        if (inner.size() == 0)
        {
            map.remove(name);
        }
    };
    try
    {
        auto candidate = YAML::Clone(m_scene);
        for (const auto &[path, value] : fields)
        {
            set(candidate, "environment." + path, value);
        }
        SceneEnvironment::FromScene(candidate); // Throws if it can't be read any more.
        if (YAML::Dump(m_scene) != YAML::Dump(candidate))
        {
            m_scene = candidate;
            m_dirty = true;
        }
        m_error.clear();
        return true;
    }
    catch (const YAML::Exception &error)
    {
        m_error = error.msg + ".";
        return false;
    }
}

bool SceneDocument::SetCamera(const std::optional<SceneCamera> &camera)
{
    if (!m_loaded)
    {
        m_error = "No scene is open.";
        return false;
    }
    auto candidate = YAML::Clone(m_scene);
    if (!camera)
    {
        candidate.remove("camera");
    }
    else
    {
        const auto round = [](float value) { return std::round(static_cast<double>(value) * 100.0) / 100.0; };
        YAML::Node block = candidate["camera"];
        const char *axes[] = {"x", "y", "z"};
        for (int i = 0; i < 3; ++i)
        {
            block["position"][axes[i]] = round(camera->position[i]);
        }
        block["yaw"] = round(camera->yaw);
        block["pitch"] = round(camera->pitch);
        const bool perspective = camera->viewHeight <= 0.0f;
        block[perspective ? "fov" : "viewHeight"] = perspective ? round(camera->fov) : std::max(round(camera->viewHeight), 0.01);
        block.remove(perspective ? "viewHeight" : "fov");
    }
    if (YAML::Dump(m_scene) != YAML::Dump(candidate))
    {
        m_scene = candidate;
        m_dirty = true;
    }
    m_error.clear();
    return true;
}
