/**
 * @file LuaUIState.cpp
 * @brief Reactive UI state manager backed by Lua VM
 *
 * Purpose: Manages UI data loaded from Lua files with automatic change detection.
 * Provides path-based access to nested tables and expression evaluation.
 *
 * State file format: Lua file returns table with `data` and optional `computed` sections
 * Example: return { data = { fps = 60 }, computed = { ... } }
 *
 * Integration:
 * - ExpressionCache: All expression evaluation goes through cache (99.8% hit rate)
 * - TemplateParser: Calls EvaluateCondition/AsString for v-if and {{ }} directives
 * - ReactiveUI: Checks IsDirty() to skip unnecessary re-renders
 */

#include "systems/LuaUIState.h"
#include "util/Logger.h"
#include "util/SourceText.h"
#include "controllers/ScriptManager.h"
#include <vector>

LuaUIState::LuaUIState()
    : m_lua(nullptr), m_isDirty(true), m_isReady(false)
{
    // Get reference to ScriptManager's Lua VM
    ScriptManager &scriptMgr = ScriptManager::GetInstance();
    m_lua = &scriptMgr.GetLuaState();

    // Initialize expression cache
    m_exprCache = std::make_unique<ExpressionCache>();
    m_exprCache->Initialize(m_lua);
}

bool LuaUIState::LoadStateFile(const std::string &path)
{
    try
    {
        LOG_INFO("[LuaUIState] Loading state file: {}", path);
        return LoadStateText(SourceText::Read(path), path);
    }
    catch (const std::exception &e)
    {
        m_error = e.what();
        LOG_ERROR("[LuaUIState] Failed to load file: {}", m_error);
        return false;
    }
}

bool LuaUIState::LoadStateText(const std::string &text, const std::string &name)
{
    m_error.clear();
    if (!m_lua)
    {
        LOG_ERROR("[LuaUIState] Lua state not initialized");
        return false;
    }

    try
    {
        // Execute the text, which should return a table. The @ makes Lua name the file in its messages.
        sol::load_result loadResult = m_lua->load(text, "@" + name);

        if (!loadResult.valid())
        {
            sol::error err = loadResult;
            m_error = err.what();
            LOG_ERROR("[LuaUIState] Failed to load file: {}", m_error);
            return false;
        }

        // Call the loaded chunk to get the returned table
        sol::protected_function_result result = loadResult();

        if (!result.valid())
        {
            sol::error err = result;
            m_error = err.what();
            LOG_ERROR("[LuaUIState] Failed to execute file: {}", m_error);
            return false;
        }

        // The result should be a table
        if (!result[0].is<sol::table>())
        {
            m_error = "The file has to return a table.";
            LOG_ERROR("[LuaUIState] File did not return a table");
            return false;
        }

        m_stateTable = result[0];
        m_scopes.clear();

        // Back-compat: allow templates/expressions to reference `data` fields without the `data.` prefix.
        // This is done by setting a metatable on the root state table that forwards missing lookups and
        // writes to the `data` table (while preserving any existing metatable behavior).
        try
        {
            sol::object dataObj = m_stateTable.raw_get<sol::object>("data");
            if (dataObj.valid() && dataObj.is<sol::table>())
            {
                sol::object metaObj = m_stateTable[sol::metatable_key];
                sol::table meta = (metaObj.valid() && metaObj.is<sol::table>()) ? metaObj.as<sol::table>() : m_lua->create_table();

                sol::object prevIndexObj = meta.raw_get<sol::object>("__index");
                sol::object prevNewIndexObj = meta.raw_get<sol::object>("__newindex");

                meta.set_function("__index", [prevIndexObj](sol::table t, sol::object key) -> sol::object
                {
                    sol::object dataInnerObj = t.raw_get<sol::object>("data");
                    if (dataInnerObj.valid() && dataInnerObj.is<sol::table>())
                    {
                        sol::table dataTable = dataInnerObj.as<sol::table>();

                        if (key.is<std::string>())
                        {
                            const std::string k = key.as<std::string>();
                            sol::object v = dataTable.raw_get<sol::object>(k);
                            if (v.valid() && v.get_type() != sol::type::lua_nil)
                            {
                                return v;
                            }
                        }
                        else if (key.is<int>())
                        {
                            int k = key.as<int>();
                            sol::object v = dataTable.raw_get<sol::object>(k);
                            if (v.valid() && v.get_type() != sol::type::lua_nil)
                            {
                                return v;
                            }
                        }
                    }

                    if (prevIndexObj.valid() && prevIndexObj.get_type() != sol::type::lua_nil)
                    {
                        if (prevIndexObj.get_type() == sol::type::table)
                        {
                            sol::table prevIndexTable = prevIndexObj.as<sol::table>();
                            if (key.is<std::string>())
                            {
                                return prevIndexTable[key.as<std::string>()];
                            }
                            if (key.is<int>())
                            {
                                return prevIndexTable[key.as<int>()];
                            }
                        }
                        else if (prevIndexObj.get_type() == sol::type::function)
                        {
                            sol::protected_function prevIndexFn = prevIndexObj.as<sol::protected_function>();
                            sol::protected_function_result r = prevIndexFn(t, key);
                            if (r.valid())
                            {
                                return r.get<sol::object>();
                            }
                        }
                    }

                    return sol::lua_nil;
                });

                meta.set_function("__newindex", [prevNewIndexObj](sol::table t, sol::object key, sol::object value)
                {
                    bool wrote = false;
                    if (key.is<std::string>())
                    {
                        const std::string k = key.as<std::string>();
                        if (k != "data" && k != "methods" && k != "computed")
                        {
                            sol::object dataInnerObj = t.raw_get<sol::object>("data");
                            if (dataInnerObj.valid() && dataInnerObj.is<sol::table>())
                            {
                                sol::table dataTable = dataInnerObj.as<sol::table>();
                                dataTable[k] = value;
                                wrote = true;
                            }
                        }
                    }
                    else if (key.is<int>())
                    {
                        sol::object dataInnerObj = t.raw_get<sol::object>("data");
                        if (dataInnerObj.valid() && dataInnerObj.is<sol::table>())
                        {
                            sol::table dataTable = dataInnerObj.as<sol::table>();
                            dataTable[key.as<int>()] = value;
                            wrote = true;
                        }
                    }

                    if (wrote)
                    {
                        return;
                    }

                    if (prevNewIndexObj.valid() && prevNewIndexObj.get_type() != sol::type::lua_nil)
                    {
                        if (prevNewIndexObj.get_type() == sol::type::function)
                        {
                            sol::protected_function prevNewIndexFn = prevNewIndexObj.as<sol::protected_function>();
                            prevNewIndexFn(t, key, value);
                            return;
                        }
                        if (prevNewIndexObj.get_type() == sol::type::table)
                        {
                            sol::table prevNewIndexTable = prevNewIndexObj.as<sol::table>();
                            if (key.is<std::string>())
                            {
                                prevNewIndexTable[key.as<std::string>()] = value;
                                return;
                            }
                            if (key.is<int>())
                            {
                                prevNewIndexTable[key.as<int>()] = value;
                                return;
                            }
                        }
                    }

                    // Default: raw set on the state table (avoid recursion into __newindex).
                    if (key.is<std::string>())
                    {
                        t.raw_set(key.as<std::string>(), value);
                    }
                    else if (key.is<int>())
                    {
                        t.raw_set(key.as<int>(), value);
                    }
                });

                m_stateTable[sol::metatable_key] = meta;
            }
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("[LuaUIState] Failed to set data fallback metatable: {}", e.what());
        }

        m_isReady = true;
        m_isDirty = true;

        LOG_INFO("[LuaUIState] State file loaded successfully");
        return true;
    }
    catch (const std::exception &e)
    {
        LOG_ERROR("[LuaUIState] Exception loading state file: {}", e.what());
        return false;
    }
}

sol::object LuaUIState::GetValue(const std::string &key)
{
    if (!m_isReady)
    {
        return sol::lua_nil;
    }

    return NavigatePath(key);
}

sol::table &LuaUIState::CurrentEnvironment()
{
    return m_scopes.empty() ? m_stateTable : m_scopes.back();
}

sol::table LuaUIState::PushScope()
{
    // A scope is an empty table whose lookups fall through to the enclosing scope
    // (and finally to the state table), so loop variables shadow state fields.
    sol::table scope = m_lua->create_table();
    sol::table meta = m_lua->create_table();
    meta["__index"] = CurrentEnvironment();
    scope[sol::metatable_key] = meta;
    m_scopes.push_back(scope);
    return scope;
}

void LuaUIState::PopScope()
{
    if (!m_scopes.empty())
    {
        m_scopes.pop_back();
    }
}

uint32_t LuaUIState::CompileExpression(const std::string &expression)
{
    if (!m_isReady || !m_exprCache || !m_exprCache->IsInitialized())
    {
        return UINT32_MAX;
    }
    return m_exprCache->GetOrCompile(expression);
}

sol::object LuaUIState::EvaluateObject(const std::string &expression)
{
    uint32_t exprId = CompileExpression(expression);
    if (exprId == UINT32_MAX)
    {
        return sol::lua_nil;
    }
    return m_exprCache->Evaluate(exprId, CurrentEnvironment());
}

bool LuaUIState::EvaluateCondition(const std::string &expression)
{
    uint32_t exprId = CompileExpression(expression);
    if (exprId == UINT32_MAX)
    {
        return false;
    }
    return m_exprCache->EvaluateAsBool(exprId, CurrentEnvironment());
}

std::string LuaUIState::EvaluateAsString(const std::string &expression)
{
    if (!m_isReady)
    {
        LOG_WARNING("[LuaUIState] Cannot evaluate '{}': state not ready", expression);
        return "";
    }

    uint32_t exprId = CompileExpression(expression);
    if (exprId == UINT32_MAX)
    {
        return "";
    }
    return m_exprCache->EvaluateAsString(exprId, CurrentEnvironment());
}

sol::object LuaUIState::NavigatePath(const std::string &path)
{
    if (!m_isReady)
    {
        return sol::lua_nil;
    }

    // Split path by dots and navigate through tables.
    // Important: a leaf value being nil is not always an error (e.g., "data.selectedEntityId" when nothing is selected).
    // Only treat missing intermediate keys as errors.
    sol::object current = m_stateTable;
    size_t start = 0;
    while (start <= path.size())
    {
        size_t dot = path.find('.', start);
        const bool last = (dot == std::string::npos);
        const std::string key = path.substr(start, last ? std::string::npos : dot - start);

        if (current.get_type() != sol::type::table)
        {
            return sol::lua_nil;
        }

        sol::table table = current.as<sol::table>();
        current = table[key];

        if (!current.valid() || current.get_type() == sol::type::lua_nil)
        {
            if (!last)
            {
                LOG_ERROR("[LuaUIState] Key not found: {} in path: {}", key, path);
            }
            return sol::lua_nil;
        }

        if (last)
        {
            break;
        }
        start = dot + 1;
    }

    return current;
}
