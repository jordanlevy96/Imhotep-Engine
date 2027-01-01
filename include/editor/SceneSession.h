/** @file SceneSession.h Editor scene commands and preview staging. */
#pragma once

#include "editor/SceneDocument.h"
#include "systems/SceneEffect.h"
#include <array>
#include <functional>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

/** Opaque object identity valid only for its originating session and document. */
class AuthoredObjectHandle
{
private:
    friend class SceneSession;
    AuthoredObjectHandle(uint64_t owner, uint64_t document, uint64_t value)
        : m_owner(owner), m_document(document), m_value(value) {}
    uint64_t m_owner = 0;
    uint64_t m_document = 0;
    uint64_t m_value = 0;
};

/** Maintains document identity and revision for optimistic edits. */
class SceneSession
{
public:
    /// Fields copied together for a consistent external read.
    struct AuthoredSnapshot
    {
        std::string documentIdentity;
        uint64_t revision = 0;
        std::string path;
        bool dirty = false;
        YAML::Node scene;
    };

    SceneSession();
    SceneSession(const SceneSession &) = delete;
    SceneSession &operator=(const SceneSession &) = delete;

    /// Runs before commit; false rejects the candidate and supplies an error.
    using PreparePreview = std::function<bool(const YAML::Node &, std::string &)>;

    /// Dirty documents require discardEdits. Rejection preserves the current document.
    bool Open(const std::string &path, bool discardEdits = false, const PreparePreview &prepare = {});
    bool Create(const std::string &name, bool discardEdits = false, const PreparePreview &prepare = {});
    bool AddObject(const std::string &name, const PreparePreview &prepare = {});
    bool RemoveObject(const std::string &name, const PreparePreview &prepare = {});
    /// See SceneDocument::RenameObject. The renamed object gets a new handle; its own name changes nothing.
    bool RenameObject(const std::string &name, const std::string &newName, const PreparePreview &prepare = {});
    /// See SceneDocument::SetComponent; a null field value removes that field. Changes with the same @p setting are one
    /// undo step until EndEditGroup(); without one, each is.
    bool SetComponent(const std::string &name, const ResourceFolders &resources, const std::string &type,
                      const YAML::Node &fields, const PreparePreview &prepare = {}, const std::string &setting = "");
    /// An object's component of this type, or an undefined node
    YAML::Node GetComponent(const std::string &name, const std::string &type) const;
    bool RemoveComponent(const std::string &name, const std::string &type, const PreparePreview &prepare = {});
    /// shader/model are names in shaders/ and models/ of resources.
    bool AssignRenderComponent(const std::string &name, const ResourceFolders &resources,
                               const std::string &shader, const std::string &model, const PreparePreview &prepare = {});
    /// script is a name in resources; shader/model are optional.
    bool AssignLuaScript(const std::string &name, const ResourceFolders &resources,
                         const std::string &script, const std::string &shader, const std::string &model,
                         const PreparePreview &prepare = {});

    /// Scripts are names in resources.
    bool SetModules(const ResourceFolders &resources, const std::vector<std::string> &scripts);
    bool SetCapability(const std::string &name, bool enabled);
    bool SetStrictMode(bool enabled);

    /// Empty path saves to the current path.
    bool Save(const std::string &path = "");
    /// The scene as Save() would write it, without the field that is being typed if that isn't valid yet.
    std::string GetText() const { return m_document.GetText(); }
    bool SetPosition(const std::string &name, double x, double y, double z);
    /// Degrees; see SceneTransform::FromDegrees for the order.
    bool SetRotation(const std::string &name, double x, double y, double z);
    /// Successful authored changes advance this optimistic-concurrency revision.
    uint64_t GetRevision() const { return m_revision; }

    /// Stable within a document; changes after successful Open or Create.
    std::string GetDocumentIdentity() const;

    /// Detached copy of document identity, revision, path, dirty state, and YAML.
    AuthoredSnapshot GetAuthoredSnapshot() const;

    /// Returns a document-scoped handle, or empty when the name is absent.
    std::optional<AuthoredObjectHandle> GetObjectHandle(const std::string &name) const;

    /// Returns names paired with current-document handles.
    std::vector<std::pair<std::string, AuthoredObjectHandle>> GetObjectHandles() const;

    /// For external clients: returns the object's name when expectedRevision is current, no invalid
    /// transform draft is pending, and the handle belongs to this document; otherwise sets GetError().
    std::optional<std::string> ResolveForEdit(const AuthoredObjectHandle &handle, uint64_t expectedRevision);
    /// Same revision and draft checks, for edits that do not target one object (e.g. AddObject, Save).
    bool CheckRevision(uint64_t expectedRevision);

    /// Rejects stale handles/revisions and invalid coordinates; failure sets GetError().
    bool SetPosition(const AuthoredObjectHandle &handle, uint64_t expectedRevision,
                     double x, double y, double z);

    /// Revision-checked position edit by object name, for clients outside the Editor (live MCP edits).
    /// Each call is its own undo step; rejects stale revisions and pending invalid field drafts.
    bool SetPosition(const std::string &name, uint64_t expectedRevision, double x, double y, double z,
                     const PreparePreview &prepare = {});

    /// Restores the last handle-based position edit if it is still the newest history entry and
    /// the handle and revision match. Kept for existing MCP clients; Undo() covers every edit.
    bool UndoPosition(const AuthoredObjectHandle &handle, uint64_t expectedRevision);

    /// Maximum number of undoable edits kept; the oldest is dropped first.
    static constexpr size_t MaxHistory = 100;

    /// Restores the document before the newest edit. Each step advances the revision once.
    /// Open and Create clear the history; Save keeps it and updates which state counts as clean.
    bool Undo(const PreparePreview &prepare = {});
    /// Reapplies the newest undone edit; any new edit clears the redo history.
    bool Redo(const PreparePreview &prepare = {});
    /// Revision-checked forms for external clients.
    bool Undo(uint64_t expectedRevision);
    bool Redo(uint64_t expectedRevision);
    /// Ends the current run of same-field edits (typing, or the drag of a slider or an object), so the next one starts a new undo step.
    /// Call when focus or selection changes, and when a slider or an object is let go.
    void EndEditGroup() { m_mergeKey.clear(); }
    bool CanUndo() const { return !m_undo.empty(); }
    bool CanRedo() const { return !m_redo.empty(); }
    size_t GetUndoDepth() const { return m_undo.size(); }
    size_t GetRedoDepth() const { return m_redo.size(); }

    /// Invalid field text remains a dirty draft and blocks saving until corrected or discarded.
    bool SetScaleText(const std::string &name, size_t axis, const std::string &text);
    bool SetPositionText(const std::string &name, size_t axis, const std::string &text);
    /// Degrees around one axis.
    bool SetRotationText(const std::string &name, size_t axis, const std::string &text);
    /// An object's `transform.<group>` (pos, rotation or scale), with what the scene means where it says nothing.
    std::array<double, 3> GetTransform(const std::string &name, const std::string &group) const;
    /// Sets all of it. Edits to the same group are one undo step until EndEditGroup(). Setting what is there changes
    /// nothing.
    bool SetTransform(const std::string &name, const std::string &group, const std::array<double, 3> &values);
    /// Sets a field the scene gives an object's Lua script; no value removes it, so the script's own counts again.
    /// Edits to the same field are one undo step until EndEditGroup(). Setting what is there changes nothing.
    bool SetScriptField(const std::string &name, const ResourceFolders &resources, const std::string &key,
                        const std::optional<std::string> &value);
    /// Screen effects; see SceneDocument. Changes to one setting are one undo step until EndEditGroup(), and setting
    /// what is there changes nothing.
    bool AddEffect(const ResourceFolders &resources, const std::string &name);
    bool UseEffectPreset(const ResourceFolders &resources, const std::string &id, bool replace);
    bool RemoveEffect(size_t index);
    bool MoveEffect(size_t index, size_t to);
    bool SetEffect(const ResourceFolders &resources, size_t index, const YAML::Node &fields);
    /// Changes to the scene's light; see SceneDocument::SetEnvironment. Changes with the same @p setting are one undo step
    /// until EndEditGroup(), and setting what is there changes nothing.
    bool SetEnvironment(const std::string &setting, const std::map<std::string, std::optional<std::string>> &fields);
    /// See SceneDocument::SetCamera. One undo step.
    bool SetCamera(const std::optional<SceneCamera> &camera);
    /// Nothing if the scene has none, or one that can't be read.
    std::optional<SceneCamera> GetCamera() const;
    /// The scene's effects in drawing order, empty if its list can't be read.
    std::vector<SceneEffect> GetEffects() const;
    void DiscardInvalidTransformDrafts(const std::string &name);

    /** Returns a detached copy of the current authored YAML. */
    YAML::Node Snapshot() const { return m_document.Snapshot(); }
    /// Includes invalid transform drafts that are not yet in the document.
    bool IsDirty() const { return m_document.IsDirty() || !m_invalidTransforms.empty(); }
    const std::string &GetPath() const { return m_path; }
    const std::string &GetError() const { return m_error; }

private:
    /// One saved document state. positionHandle marks handle-based position edits for UndoPosition.
    struct HistoryEntry
    {
        SceneDocument document;
        uint64_t stateId = 0;
        std::optional<uint64_t> positionHandle;
    };
    bool AdvanceRevision();
    /// Records the current document in the undo history and makes candidate current.
    /// Consecutive commits with the same non-empty mergeKey share one history entry.
    void Commit(SceneDocument &&candidate, const std::string &mergeKey = {},
                std::optional<uint64_t> positionHandle = std::nullopt);
    bool Step(std::vector<HistoryEntry> &from, std::vector<HistoryEntry> &to, const char *verb,
              const PreparePreview &prepare);
    void ClearHistory();
    void ResetObjectHandles();
    void SyncObjectHandles();
    std::optional<std::string> ResolveObjectHandle(const AuthoredObjectHandle &handle) const;
    bool SetTransformText(const std::string &name, const std::string &group, size_t axis, const std::string &text);
    bool Edit(const std::function<bool(SceneDocument &)> &operation, const PreparePreview &prepare,
              const std::string &mergeKey = {});
    std::set<std::pair<std::string, size_t>> m_invalidTransforms;
    SceneDocument m_document;
    uint64_t m_sessionId = 0;
    uint64_t m_documentId = 0;
    uint64_t m_revision = 0;
    uint64_t m_nextHandleValue = 1;
    std::map<std::string, uint64_t> m_objectHandles;
    std::map<uint64_t, std::string> m_handleObjects;
    std::vector<HistoryEntry> m_undo;
    std::vector<HistoryEntry> m_redo;
    uint64_t m_nextStateId = 1;
    uint64_t m_stateId = 0;
    uint64_t m_savedStateId = 0; ///< 0 means no state matches the file on disk.
    std::string m_mergeKey;
    std::string m_path;
    std::string m_error;
};
