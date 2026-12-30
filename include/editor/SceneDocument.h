/** @file SceneDocument.h Authored YAML scene data and persistence. */
#pragma once

#include "systems/SceneCamera.h"
#include <yaml-cpp/yaml.h>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include <memory>

/** One thing in a scene that would stop the game from loading it as authored. */
struct SceneProblem
{
    int line = 0;        ///< 1-based line in file, or 0 if unknown
    std::string object;  ///< Object it belongs to; empty for scene-level problems
    std::string message;
    std::string file;    ///< Resource-relative Lua file it is in; empty for the scene file itself
};

/** Edits authored scene data without executing runtime scripts. */
class SceneDocument
{
public:
    SceneDocument() = default;
    /// Moves rebind the YAML tree instead of assigning through it (YAML::Node's operator= writes
    /// into every node sharing the target), so a moved-from document never aliases the new one.
    /// Copies are not allowed; use Clone() for an independent document.
    SceneDocument(SceneDocument &&other) noexcept;
    SceneDocument &operator=(SceneDocument &&other) noexcept;
    SceneDocument(const SceneDocument &) = delete;
    SceneDocument &operator=(const SceneDocument &) = delete;

    bool Create(const std::string &name);
    bool AddObject(const std::string &name);
    /// Refuses while another object's Lighting component names this object as its light.
    bool RemoveObject(const std::string &name);
    /// Lighting components that name the object as their light follow. Refuses while the object runs a script, which has
    /// to have its object's name.
    bool RenameObject(const std::string &name, const std::string &newName);

    /// Component types SetComponent can author: RenderComponent, Sprite, LuaScript, Lighting.
    static const std::vector<std::string> &AuthorableComponentTypes();
    /// Files a Sprite can show, with their dot
    static const std::vector<std::string> &PictureExtensions();
    /// Adds a component of this type, or merges fields into the object's existing one. A null field
    /// value removes that field; other values must be scalars. The merged component is validated
    /// (shader/model/script paths exist under resourceRoot, a Lighting light is an earlier object),
    /// and unknown authored fields are preserved.
    bool SetComponent(const std::string &name, const std::string &resourceRoot,
                      const std::string &type, const YAML::Node &fields);
    /// Removes the object's single component of this type.
    bool RemoveComponent(const std::string &name, const std::string &type);

    /// shader/model are relative to resourceRoot/shaders and /models; other component fields are preserved.
    bool AssignRenderComponent(const std::string &name, const std::string &resourceRoot,
                               const std::string &shader, const std::string &model);
    /// script is relative to resourceRoot; optional shader/model use its subdirectories.
    bool AssignLuaScript(const std::string &name, const std::string &resourceRoot,
                         const std::string &script, const std::string &shader, const std::string &model);

    /// Resolves script paths from resourceRoot; validates without executing them.
    bool SetModules(const std::string &resourceRoot, const std::vector<std::string> &scripts);
    bool SetCapability(const std::string &name, bool enabled);
    bool SetStrictMode(bool enabled);

    // Screen effects, by their place in SceneEffect::ListFromScene(). The first change also turns environment.glow,
    // the older way to write a Bloom, into an entry of the list.
    /// Puts an effect at the end of the list. It must be a file in resourceRoot/shaders/effects.
    bool AddEffect(const std::string &resourceRoot, const std::string &name);
    /// Copies the effects of an EffectPreset to the end of the list, or in place of what is there.
    bool UseEffectPreset(const std::string &resourceRoot, const std::string &id, bool replace);
    bool RemoveEffect(size_t index);
    /// Takes an effect out of the list and puts it back so that it ends up at place @p to.
    bool MoveEffect(size_t index, size_t to);
    /// Changes `enabled` or settings of an effect. A null value removes the field, so the shader's own counts again.
    bool SetEffect(const std::string &resourceRoot, size_t index, const YAML::Node &fields);

    /// Sets fields of the scene's `environment` by path, such as "sun.color.r". No value takes a field out, and a map
    /// that is left empty with it. Keeps the scene as it was if the light could then not be read.
    bool SetEnvironment(const std::map<std::string, std::optional<std::string>> &fields);

    /// Writes the scene's `camera` block, where the game starts to look from, or takes it out.
    bool SetCamera(const std::optional<SceneCamera> &camera);

    SceneDocument Clone() const;
    bool IsLoaded() const { return m_loaded; }

    // Failure leaves the current document intact; authored data is not instantiated here.
    bool Load(const std::string &path);

    /// Every missing file, bad light reference, unknown component type and missing field, not only the first.
    /// Lines are those of the loaded file. Runs no scripts.
    std::vector<SceneProblem> FindProblems(const std::string &resourceRoot) const;
    bool SetPosition(const std::string &objectName, double x, double y, double z);
    bool SetScale(const std::string &objectName, double x, double y, double z);
    /// Degrees; see SceneTransform::FromDegrees for the order.
    bool SetRotation(const std::string &objectName, double x, double y, double z);

    /// A field the scene gives an object's Lua script, or empty when it leaves the script's own value.
    std::optional<std::string> GetScriptField(const std::string &objectName, const std::string &key) const;

    /// Whether relative names an existing file with this extension inside root.
    static bool IsResourceFile(const std::string &root, const std::string &relative, const std::string &extension);

    /// Writes through a sibling temporary file; failure retains dirty state. Rewrites only the lines of the opened
    /// file that edits changed, so comments, order and layout stay (YamlText::Update says what goes with what).
    bool Save(const std::string &path);

    /** Returns a detached copy; edits to it do not modify this document. */
    YAML::Node Snapshot() const { return YAML::Clone(m_scene); }
    bool IsDirty() const { return m_dirty; }
    /// Used by history restores, where the clean state depends on the last save.
    void SetDirty(bool dirty) { m_dirty = dirty; }
    const std::string &GetError() const { return m_error; }
    /// 1-based line of the last Load failure, or 0 if unknown.
    int GetErrorLine() const { return m_errorLine; }

private:
    bool SetTransformVector(const std::string &objectName, const std::string &group, double x, double y, double z);
    /// Merges fields into the object's component of fields["type"]; a null value removes that field.
    bool AssignComponent(const std::string &name, const YAML::Node &fields);
    /// Runs edit on a copy of the effects list and keeps the result if the scene can still be read.
    bool EditEffects(const std::function<bool(std::vector<YAML::Node> &)> &edit);
    bool FailLoad(const YAML::Node &where, const std::string &message);
    std::vector<SceneProblem> ComponentProblems(const std::string &objectName, const std::string &resourceRoot,
                                                const YAML::Node &component) const;
    bool ValidateComponent(const std::string &objectName, const std::string &resourceRoot,
                           const YAML::Node &component);
    YAML::Node m_scene;
    /// The file as it was opened, shared by the copies in the undo history. Every save starts from it, so undoing
    /// a removal brings the comments back even after a save.
    std::shared_ptr<const std::string> m_source;
    bool m_loaded = false;
    bool m_dirty = false;
    std::string m_error;
    int m_errorLine = 0;
};
