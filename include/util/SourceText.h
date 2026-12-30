/** @file SourceText.h Text of the source files that the editor can edit while the engine uses them. */
#pragma once

#include <string>

/**
 * @brief Reads a source file, or the unsaved text that the editor has for it
 *
 * Shader, ShaderSetting, SceneEffect, ReactiveUI and LuaUIState read through this, so typing in the editor changes the
 * picture and the controls before the file is saved. Nothing sets a draft in the game. Main thread only.
 */
namespace SourceText
{
    /// Throws std::runtime_error if there is neither a draft nor a file
    std::string Read(const std::string &path);

    /// From now on Read() gives this text for @p path
    void SetDraft(const std::string &path, const std::string &text);

    /// Back to the file
    void ClearDraft(const std::string &path);

    bool HasDraft(const std::string &path);
}
