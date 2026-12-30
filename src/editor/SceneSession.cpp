/** @file SceneSession.cpp Scene command validation and transactional preview staging. */
#include "editor/SceneSession.h"
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <limits>
#include <atomic>
#include <string>

namespace
{
    std::atomic<uint64_t> gNextSceneSessionId{1};
    constexpr const char *kAxes[] = {"x", "y", "z"};

    bool SetGroup(SceneDocument &document, const std::string &name, const std::string &group,
                  const std::array<double, 3> &values)
    {
        const auto set = group == "scale"      ? &SceneDocument::SetScale
                         : group == "rotation" ? &SceneDocument::SetRotation
                                               : &SceneDocument::SetPosition;
        return (document.*set)(name, values[0], values[1], values[2]);
    }
}

SceneSession::SceneSession()
    : m_sessionId(gNextSceneSessionId.fetch_add(1))
{
}

bool SceneSession::AdvanceRevision()
{
    if (m_revision == std::numeric_limits<uint64_t>::max())
    {
        m_error = "Scene revision limit reached";
        return false;
    }
    ++m_revision;
    return true;
}

std::string SceneSession::GetDocumentIdentity() const
{
    if (!m_document.IsLoaded())
    {
        return {};
    }
    return std::to_string(m_sessionId) + ":" + std::to_string(m_documentId);
}

SceneSession::AuthoredSnapshot SceneSession::GetAuthoredSnapshot() const
{
    AuthoredSnapshot snapshot;
    snapshot.documentIdentity = GetDocumentIdentity();
    snapshot.revision = m_revision;
    snapshot.path = m_path;
    snapshot.dirty = IsDirty();
    snapshot.scene = m_document.Snapshot();
    return snapshot;
}

void SceneSession::ResetObjectHandles()
{
    ++m_documentId;
    m_nextHandleValue = 1;
    m_objectHandles.clear();
    m_handleObjects.clear();
    ClearHistory();
    SyncObjectHandles();
}

void SceneSession::SyncObjectHandles()
{
    const auto snapshot = m_document.Snapshot();
    std::set<std::string> currentNames;
    for (const auto &object : snapshot["scene"]["objects"])
    {
        currentNames.insert(object["name"].as<std::string>());
    }
    for (auto it = m_objectHandles.begin(); it != m_objectHandles.end();)
    {
        if (currentNames.find(it->first) == currentNames.end())
        {
            m_handleObjects.erase(it->second);
            it = m_objectHandles.erase(it);
        }
        else
        {
            ++it;
        }
    }
    for (const auto &name : currentNames)
    {
        if (m_objectHandles.find(name) == m_objectHandles.end())
        {
            const uint64_t handle = m_nextHandleValue++;
            m_objectHandles.emplace(name, handle);
            m_handleObjects.emplace(handle, name);
        }
    }
}

std::optional<AuthoredObjectHandle> SceneSession::GetObjectHandle(const std::string &name) const
{
    const auto it = m_objectHandles.find(name);
    if (!m_document.IsLoaded() || it == m_objectHandles.end())
    {
        return std::nullopt;
    }
    return AuthoredObjectHandle(m_sessionId, m_documentId, it->second);
}

std::vector<std::pair<std::string, AuthoredObjectHandle>> SceneSession::GetObjectHandles() const
{
    std::vector<std::pair<std::string, AuthoredObjectHandle>> handles;
    if (!m_document.IsLoaded())
    {
        return handles;
    }
    handles.reserve(m_objectHandles.size());
    for (const auto &object : m_objectHandles)
    {
        handles.emplace_back(object.first, AuthoredObjectHandle(m_sessionId, m_documentId, object.second));
    }
    return handles;
}

std::optional<std::string> SceneSession::ResolveObjectHandle(const AuthoredObjectHandle &handle) const
{
    if (handle.m_owner != m_sessionId || handle.m_document != m_documentId)
    {
        return std::nullopt;
    }
    const auto it = m_handleObjects.find(handle.m_value);
    if (it == m_handleObjects.end())
    {
        return std::nullopt;
    }
    return it->second;
}

bool SceneSession::Open(const std::string &path, bool discardEdits, const PreparePreview &prepare)
{
    if (IsDirty() && !discardEdits)
    {
        m_error = "Unsaved scene changes. Save first, or choose Discard and Open.";
        return false;
    }
    SceneDocument candidate;
    if (!candidate.Load(path))
    {
        m_error = candidate.GetError();
        return false;
    }
    try
    {
        if (prepare && !prepare(candidate.Snapshot(), m_error))
        {
            return false;
        }
    }
    catch (const std::exception &error)
    {
        m_error = error.what();
        return false;
    }
    if (!AdvanceRevision())
    {
        return false;
    }
    m_document = std::move(candidate);
    m_invalidTransforms.clear();
    m_path = path;
    ResetObjectHandles();
    m_savedStateId = m_stateId;
    m_error.clear();
    return true;
}

bool SceneSession::Save(const std::string &path)
{
    if (!m_invalidTransforms.empty())
    {
        m_error = "Fix the invalid transform before saving.";
        return false;
    }
    const std::string destination = path.empty() ? m_path : path;
    if (destination.empty() || !m_document.Save(destination))
    {
        m_error = destination.empty() ? "Use Save As to choose a scene destination." : m_document.GetError();
        return false;
    }
    m_path = destination;
    m_savedStateId = m_stateId;
    m_mergeKey.clear();
    m_error.clear();
    return true;
}

bool SceneSession::SetPosition(const std::string &name, double x, double y, double z)
{
    auto candidate = m_document.Clone();
    if (!candidate.SetPosition(name, x, y, z))
    {
        m_error = candidate.GetError();
        return false;
    }
    if (!AdvanceRevision())
    {
        return false;
    }
    Commit(std::move(candidate));
    m_error.clear();
    return true;
}

bool SceneSession::SetPosition(const AuthoredObjectHandle &handle, uint64_t expectedRevision,
                              double x, double y, double z)
{
    if (expectedRevision != m_revision)
    {
        m_error = "Scene revision conflict";
        return false;
    }
    if (!m_invalidTransforms.empty())
    {
        m_error = "Fix the invalid transform before editing the scene.";
        return false;
    }
    const auto name = ResolveObjectHandle(handle);
    if (!name)
    {
        m_error = "Authored object handle is stale or belongs to another session.";
        return false;
    }
    auto candidate = m_document.Clone();
    if (!candidate.SetPosition(*name, x, y, z))
    {
        m_error = candidate.GetError();
        return false;
    }
    if (!AdvanceRevision())
    {
        return false;
    }
    Commit(std::move(candidate), {}, handle.m_value);
    m_error.clear();
    return true;
}

bool SceneSession::SetPosition(const std::string &name, uint64_t expectedRevision, double x, double y, double z,
                               const PreparePreview &prepare)
{
    if (expectedRevision != m_revision)
    {
        m_error = "Scene revision conflict";
        return false;
    }
    m_mergeKey.clear();
    return Edit([&](SceneDocument &candidate) { return candidate.SetPosition(name, x, y, z); }, prepare);
}

bool SceneSession::UndoPosition(const AuthoredObjectHandle &handle, uint64_t expectedRevision)
{
    if (expectedRevision != m_revision)
    {
        m_error = "Scene revision conflict";
        return false;
    }
    if (!m_invalidTransforms.empty())
    {
        m_error = "Fix the invalid transform before undoing.";
        return false;
    }
    if (!ResolveObjectHandle(handle) || m_undo.empty() || m_undo.back().positionHandle != handle.m_value)
    {
        m_error = "No undoable position edit exists for this object handle.";
        return false;
    }
    return Step(m_undo, m_redo, "undo", {});
}

bool SceneSession::Undo(const PreparePreview &prepare)
{
    return Step(m_undo, m_redo, "undo", prepare);
}

bool SceneSession::Redo(const PreparePreview &prepare)
{
    return Step(m_redo, m_undo, "redo", prepare);
}

bool SceneSession::Undo(uint64_t expectedRevision)
{
    if (expectedRevision != m_revision)
    {
        m_error = "Scene revision conflict";
        return false;
    }
    return Undo();
}

bool SceneSession::Redo(uint64_t expectedRevision)
{
    if (expectedRevision != m_revision)
    {
        m_error = "Scene revision conflict";
        return false;
    }
    return Redo();
}

void SceneSession::Commit(SceneDocument &&candidate, const std::string &mergeKey,
                          std::optional<uint64_t> positionHandle)
{
    // A run of edits to one text field (one keystroke each) undoes as a single step.
    const bool merge = !mergeKey.empty() && mergeKey == m_mergeKey && !m_undo.empty();
    if (!merge)
    {
        m_undo.push_back(HistoryEntry{std::move(m_document), m_stateId, positionHandle});
        if (m_undo.size() > MaxHistory)
        {
            m_undo.erase(m_undo.begin());
        }
    }
    m_redo.clear();
    m_mergeKey = mergeKey;
    m_document = std::move(candidate);
    m_stateId = m_nextStateId++;
    SyncObjectHandles();
}

bool SceneSession::Step(std::vector<HistoryEntry> &from, std::vector<HistoryEntry> &to, const char *verb,
                        const PreparePreview &prepare)
{
    if (!m_document.IsLoaded())
    {
        m_error = "No scene is open";
        return false;
    }
    if (!m_invalidTransforms.empty())
    {
        m_error = std::string("Fix the invalid transform before you ") + verb + ".";
        return false;
    }
    if (from.empty())
    {
        m_error = std::string("Nothing to ") + verb + ".";
        return false;
    }
    auto candidate = from.back().document.Clone();
    candidate.SetDirty(from.back().stateId != m_savedStateId);
    try
    {
        if (prepare && !prepare(candidate.Snapshot(), m_error))
        {
            return false;
        }
    }
    catch (const std::exception &error)
    {
        m_error = error.what();
        return false;
    }
    if (!AdvanceRevision())
    {
        return false;
    }
    HistoryEntry restored = std::move(from.back());
    from.pop_back();
    // The entry moving the other way keeps the restored entry's position marker, so a redo of
    // an undone position edit can again be undone with UndoPosition.
    to.push_back(HistoryEntry{std::move(m_document), m_stateId, restored.positionHandle});
    m_document = std::move(candidate);
    m_stateId = restored.stateId;
    m_mergeKey.clear();
    SyncObjectHandles();
    m_error.clear();
    return true;
}

void SceneSession::ClearHistory()
{
    m_undo.clear();
    m_redo.clear();
    m_mergeKey.clear();
    m_stateId = m_nextStateId++;
    m_savedStateId = 0;
}

bool SceneSession::SetPositionText(const std::string &name, size_t axis, const std::string &text)
{
    return SetTransformText(name, "pos", axis, text);
}

bool SceneSession::SetScaleText(const std::string &name, size_t axis, const std::string &text)
{
    return SetTransformText(name, "scale", axis, text);
}

bool SceneSession::SetRotationText(const std::string &name, size_t axis, const std::string &text)
{
    return SetTransformText(name, "rotation", axis, text);
}

bool SceneSession::SetRotation(const std::string &name, double x, double y, double z)
{
    return Edit([&](SceneDocument &document) { return document.SetRotation(name, x, y, z); }, {});
}

bool SceneSession::SetTransformText(const std::string &name, const std::string &group, size_t axis, const std::string &text)
{
    const size_t draftAxis = axis + (group == "scale" ? 3 : group == "rotation" ? 6 : 0);
    if (!m_document.IsLoaded())
    {
        m_error = "No scene is open";
        return false;
    }
    char *end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    const bool parsed = end != text.c_str();
    while (end && std::isspace(static_cast<unsigned char>(*end)))
    {
        ++end;
    }
    if (axis > 2 || text.empty() || !parsed || !end || *end != '\0' ||
        !std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
    {
        m_invalidTransforms.insert({name, draftAxis});
        m_error = "Transform value must be a finite number; the scene keeps its last valid value.";
        return false;
    }
    auto candidate = m_document.Clone();
    auto values = GetTransform(name, group);
    values[axis] = value;
    if (!SetGroup(candidate, name, group, values))
    {
        m_error = candidate.GetError();
        return false;
    }
    if (!AdvanceRevision())
    {
        return false;
    }
    Commit(std::move(candidate), name + "/" + group + "/" + kAxes[axis]);
    m_error.clear();
    m_invalidTransforms.erase({name, draftAxis});
    if (!m_invalidTransforms.empty())
    {
        m_error = "Another transform field is invalid; fix it before saving.";
    }
    return true;
}

std::array<double, 3> SceneSession::GetTransform(const std::string &name, const std::string &group) const
{
    std::array<double, 3> values;
    values.fill(group == "scale" ? 1.0 : 0.0);
    const auto snapshot = m_document.Snapshot();
    for (const auto &object : snapshot["scene"]["objects"])
    {
        const auto authored = object["name"].as<std::string>() == name && object["transform"] ? object["transform"][group]
                                                                                            : YAML::Node();
        for (size_t i = 0; authored && i < values.size(); ++i)
        {
            values[i] = authored[kAxes[i]].as<double>(values[i]);
        }
    }
    return values;
}

bool SceneSession::SetTransform(const std::string &name, const std::string &group, const std::array<double, 3> &values)
{
    return GetTransform(name, group) == values ||
           Edit([&](SceneDocument &document) { return SetGroup(document, name, group, values); }, {}, name + "/" + group);
}

void SceneSession::DiscardInvalidTransformDrafts(const std::string &name)
{
    for (auto it = m_invalidTransforms.begin(); it != m_invalidTransforms.end();)
    {
        if (it->first == name)
        {
            it = m_invalidTransforms.erase(it);
        }
        else
        {
            ++it;
        }
    }
    if (m_invalidTransforms.empty())
    {
        m_error.clear();
    }
}

bool SceneSession::Create(const std::string &name, bool discardEdits, const PreparePreview &prepare)
{
    if (IsDirty() && !discardEdits)
    {
        m_error = "Unsaved scene changes. Save first, or choose Discard and New.";
        return false;
    }
    SceneDocument candidate;
    if (!candidate.Create(name))
    {
        m_error = candidate.GetError();
        return false;
    }
    try
    {
        if (prepare && !prepare(candidate.Snapshot(), m_error))
        {
            return false;
        }
    }
    catch (const std::exception &error)
    {
        m_error = error.what();
        return false;
    }
    if (!AdvanceRevision())
    {
        return false;
    }
    m_document = std::move(candidate);
    m_path.clear();
    m_invalidTransforms.clear();
    ResetObjectHandles();
    m_error.clear();
    return true;
}

bool SceneSession::Edit(const std::function<bool(SceneDocument &)> &operation, const PreparePreview &prepare,
                        const std::string &mergeKey)
{
    if (!m_invalidTransforms.empty())
    {
        m_error = "Fix the invalid transform before changing scene objects.";
        return false;
    }
    auto candidate = m_document.Clone();
    try
    {
        if (!operation(candidate))
        {
            m_error = candidate.GetError();
            return false;
        }
        if (prepare && !prepare(candidate.Snapshot(), m_error))
        {
            return false;
        }
    }
    catch (const std::exception &error)
    {
        m_error = error.what();
        return false;
    }
    if (!AdvanceRevision())
    {
        return false;
    }
    Commit(std::move(candidate), mergeKey);
    m_error.clear();
    return true;
}

bool SceneSession::AddObject(const std::string &name, const PreparePreview &prepare)
{
    return Edit([&](SceneDocument &document) { return document.AddObject(name); }, prepare);
}

bool SceneSession::AssignRenderComponent(const std::string &name, const std::string &resourceRoot,
                                        const std::string &shader, const std::string &model, const PreparePreview &prepare)
{
    return Edit([&](SceneDocument &document)
    {
        return document.AssignRenderComponent(name, resourceRoot, shader, model);
    }, prepare);
}

bool SceneSession::AssignLuaScript(const std::string &name, const std::string &resourceRoot,
                                  const std::string &script, const std::string &shader, const std::string &model,
                                  const PreparePreview &prepare)
{
    return Edit([&](SceneDocument &document)
    {
        return document.AssignLuaScript(name, resourceRoot, script, shader, model);
    }, prepare);
}

bool SceneSession::SetModules(const std::string &resourceRoot, const std::vector<std::string> &scripts)
{
    return Edit([&](SceneDocument &document) { return document.SetModules(resourceRoot, scripts); }, {});
}

bool SceneSession::SetCapability(const std::string &name, bool enabled)
{
    return Edit([&](SceneDocument &document) { return document.SetCapability(name, enabled); }, {});
}

bool SceneSession::SetStrictMode(bool enabled)
{
    return Edit([&](SceneDocument &document) { return document.SetStrictMode(enabled); }, {});
}

bool SceneSession::SetScriptField(const std::string &name, const std::string &resourceRoot, const std::string &key,
                                  const std::optional<std::string> &value)
{
    if (key.empty() || key == "type" || key == "script")
    {
        m_error = "'" + key + "' is not a script setting.";
        return false;
    }
    if (m_document.GetScriptField(name, key) == value)
    {
        m_error.clear();
        return true;
    }
    YAML::Node fields;
    fields[key] = value ? YAML::Node(*value) : YAML::Node(YAML::NodeType::Null);
    return Edit([&](SceneDocument &document)
    {
        return document.SetComponent(name, resourceRoot, "LuaScript", fields);
    }, {}, name + "/script/" + key);
}

bool SceneSession::AddEffect(const std::string &resourceRoot, const std::string &name)
{
    return Edit([&](SceneDocument &document) { return document.AddEffect(resourceRoot, name); }, {});
}

bool SceneSession::UseEffectPreset(const std::string &resourceRoot, const std::string &id, bool replace)
{
    return Edit([&](SceneDocument &document) { return document.UseEffectPreset(resourceRoot, id, replace); }, {});
}

bool SceneSession::RemoveEffect(size_t index)
{
    return Edit([&](SceneDocument &document) { return document.RemoveEffect(index); }, {});
}

bool SceneSession::MoveEffect(size_t index, size_t to)
{
    return Edit([&](SceneDocument &document) { return document.MoveEffect(index, to); }, {});
}

bool SceneSession::SetEffect(const std::string &resourceRoot, size_t index, const YAML::Node &fields)
{
    auto probe = m_document.Clone();
    if (probe.SetEffect(resourceRoot, index, fields) && YAML::Dump(probe.Snapshot()) == YAML::Dump(m_document.Snapshot()))
    {
        m_error.clear();
        return true;
    }
    std::string mergeKey;
    if (fields.IsMap() && fields.size() == 1)
    {
        mergeKey = "effects/" + std::to_string(index) + "/" + fields.begin()->first.as<std::string>();
    }
    return Edit([&](SceneDocument &document) { return document.SetEffect(resourceRoot, index, fields); }, {}, mergeKey);
}

bool SceneSession::SetEnvironment(const std::string &setting,
                                  const std::map<std::string, std::optional<std::string>> &fields)
{
    auto probe = m_document.Clone();
    if (probe.SetEnvironment(fields) && YAML::Dump(probe.Snapshot()) == YAML::Dump(m_document.Snapshot()))
    {
        m_error.clear();
        return true;
    }
    return Edit([&](SceneDocument &document) { return document.SetEnvironment(fields); }, {}, "environment/" + setting);
}

bool SceneSession::SetCamera(const std::optional<SceneCamera> &camera)
{
    EndEditGroup();
    return Edit([&](SceneDocument &document) { return document.SetCamera(camera); }, {});
}

std::optional<SceneCamera> SceneSession::GetCamera() const
{
    try
    {
        return SceneCamera::FromScene(m_document.Snapshot());
    }
    catch (const YAML::Exception &)
    {
        return std::nullopt;
    }
}

std::vector<SceneEffect> SceneSession::GetEffects() const
{
    try
    {
        return SceneEffect::ListFromScene(m_document.Snapshot());
    }
    catch (const YAML::Exception &)
    {
        return {};
    }
}

bool SceneSession::CheckRevision(uint64_t expectedRevision)
{
    if (expectedRevision != m_revision)
    {
        m_error = "Scene revision conflict";
        return false;
    }
    if (!m_invalidTransforms.empty())
    {
        m_error = "Fix the invalid transform before editing the scene.";
        return false;
    }
    return true;
}

std::optional<std::string> SceneSession::ResolveForEdit(const AuthoredObjectHandle &handle, uint64_t expectedRevision)
{
    if (!CheckRevision(expectedRevision))
    {
        return std::nullopt;
    }
    auto name = ResolveObjectHandle(handle);
    if (!name)
    {
        m_error = "Authored object handle is stale or belongs to another session.";
    }
    return name;
}

bool SceneSession::RemoveObject(const std::string &name, const PreparePreview &prepare)
{
    return Edit([&](SceneDocument &document) { return document.RemoveObject(name); }, prepare);
}

bool SceneSession::RenameObject(const std::string &name, const std::string &newName, const PreparePreview &prepare)
{
    if (name == newName && m_objectHandles.count(name) > 0)
    {
        m_error.clear();
        return true;
    }
    return Edit([&](SceneDocument &document) { return document.RenameObject(name, newName); }, prepare);
}

bool SceneSession::SetComponent(const std::string &name, const std::string &resourceRoot, const std::string &type,
                                const YAML::Node &fields, const PreparePreview &prepare, const std::string &setting)
{
    return Edit([&](SceneDocument &document)
    {
        return document.SetComponent(name, resourceRoot, type, fields);
    }, prepare, setting.empty() ? "" : name + "/" + type + "/" + setting);
}

YAML::Node SceneSession::GetComponent(const std::string &name, const std::string &type) const
{
    const auto scene = m_document.Snapshot();
    for (const auto &object : scene["scene"]["objects"])
    {
        for (const auto &component : object["components"])
        {
            if (object["name"].as<std::string>() == name && component["type"].as<std::string>("") == type)
            {
                return component;
            }
        }
    }
    return YAML::Node(YAML::NodeType::Undefined);
}

bool SceneSession::RemoveComponent(const std::string &name, const std::string &type, const PreparePreview &prepare)
{
    return Edit([&](SceneDocument &document) { return document.RemoveComponent(name, type); }, prepare);
}
