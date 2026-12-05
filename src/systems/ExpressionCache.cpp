/**
 * @file ExpressionCache.cpp
 * @brief Lua expression compilation cache for UI template system
 * @lines ~245
 *
 * Purpose: Eliminate repeated Lua compilation overhead (~1-2ms per expression)
 * by caching compiled functions and reusing them for subsequent evaluations.
 *
 * Key functions:
 * - GetOrCompile() - Cache lookup or compile new expression (line 14, ~45 lines)
 * - CompileExpression() - Wrap expression in Lua function (line 79, ~55 lines)
 * - Evaluate() - Execute cached function, return sol::object (line 136, ~25 lines)
 * - EvaluateAsString() - Execute and convert to string (line 163, ~35 lines)
 * - EvaluateAsBool() - Execute and convert to bool (line 200, ~35 lines)
 * - LogStatsIfNeeded() - Periodic cache statistics (line 59, ~20 lines)
 *
 * Performance:
 * - Hit rate: 99.8% (12 expressions, 6288+ evaluations in Tetris)
 * - Logs stats every 100 operations
 * - Warns if hit rate drops below 80% after warm-up
 *
 * Integration: Used by LuaUIState for all expression evaluation
 */

#include "systems/ExpressionCache.h"
#include "util/Logger.h"
#include <cmath>
#include <cstdio>
#include <regex>

// Static empty set for invalid lookups
const std::set<std::string> ExpressionCache::s_emptyDeps;

void ExpressionCache::Initialize(sol::state* lua)
{
    m_lua = lua;
    LOG_INFO("[ExpressionCache] Initialized");
}

uint32_t ExpressionCache::GetOrCompile(const std::string& expression)
{
    if (!m_lua)
    {
        LOG_ERROR("[ExpressionCache] Not initialized");
        return UINT32_MAX;
    }

    // Check if already compiled (or already known to be invalid)
    auto it = m_sourceToId.find(expression);
    if (it != m_sourceToId.end())
    {
        m_cacheHits++;
        LogStatsIfNeeded();
        return it->second;
    }

    // Cache miss - compile new expression
    m_cacheMisses++;

    sol::protected_function compiled = CompileExpression(expression);
    if (!compiled.valid())
    {
        // Remember the failure so a broken template expression is reported once
        // instead of being recompiled (and logged) on every render.
        LOG_ERROR("[ExpressionCache] Failed to compile expression: {}", expression);
        m_sourceToId[expression] = UINT32_MAX;
        return UINT32_MAX;
    }

    // Store in cache
    uint32_t id = static_cast<uint32_t>(m_expressions.size());
    CompiledExpression entry;
    entry.id = id;
    entry.source = expression;
    entry.compiled = compiled;
    entry.dependencies = AnalyzeDependencies(expression);

    m_expressions.push_back(std::move(entry));
    m_sourceToId[expression] = id;

    LOG_DEBUG("[ExpressionCache] Compiled expression #{}: '{}' (deps: {})",
              id, expression, entry.dependencies.size());

    LogStatsIfNeeded();
    return id;
}

void ExpressionCache::LogStatsIfNeeded()
{
    uint64_t totalOps = m_cacheHits + m_cacheMisses;

    // Log periodically (debug-only): avoid spamming logs on hot paths.
    if (totalOps > 0 && totalOps % 1000 == 0)
    {
        float hitRate = totalOps > 0 ? (static_cast<float>(m_cacheHits) / totalOps) * 100.0f : 0.0f;
        LOG_DEBUG("[ExpressionCache] Stats: {} hits, {} misses ({:.1f}% hit rate), {} cached expressions",
                  m_cacheHits, m_cacheMisses, hitRate, m_expressions.size());

        // Warn if hit rate is low after warm-up period
        if (totalOps > 200 && hitRate < 80.0f)
        {
            LOG_WARNING("[ExpressionCache] Low hit rate ({:.1f}%) - possible template changes or expression churn",
                        hitRate);
        }
    }
}

sol::protected_function ExpressionCache::CompileExpression(const std::string& expression)
{
    // Wrap expression in a function that can be called with an environment
    // The function returns the expression result
    std::string luaCode = "return function() return " + expression + " end";

    sol::load_result loadResult = m_lua->load(luaCode);
    if (!loadResult.valid())
    {
        sol::error err = loadResult;
        LOG_ERROR("[ExpressionCache] Load error for '{}': {}", expression, err.what());
        return sol::protected_function();
    }

    // Execute to get the function
    sol::protected_function_result result = loadResult();
    if (!result.valid())
    {
        sol::error err = result;
        LOG_ERROR("[ExpressionCache] Execution error for '{}': {}", expression, err.what());
        return sol::protected_function();
    }

    sol::object obj = result.get<sol::object>();
    if (!obj.valid() || obj.get_type() != sol::type::function)
    {
        LOG_ERROR("[ExpressionCache] Execution result for '{}' was not a function (type: {})",
                  expression, static_cast<int>(obj.get_type()));
        return sol::protected_function();
    }

    return obj.as<sol::protected_function>();
}

std::set<std::string> ExpressionCache::AnalyzeDependencies(const std::string& expression)
{
    std::set<std::string> deps;

    // Match patterns like: data.score, data.items, computed.totalScore
    // This is a simple regex approach; Phase 2 can use more sophisticated analysis
    std::regex pathRegex(R"(([a-zA-Z_]\w*(?:\.[a-zA-Z_]\w*)+))");
    std::smatch match;
    std::string searchStr = expression;

    while (std::regex_search(searchStr, match, pathRegex))
    {
        std::string path = match[1].str();
        deps.insert(path);

        // Also add parent paths for prefix matching
        // e.g., "data.items.length" -> also add "data.items", "data"
        size_t dotPos = path.find('.');
        while (dotPos != std::string::npos)
        {
            std::string parentPath = path.substr(0, dotPos);
            deps.insert(parentPath);
            dotPos = path.find('.', dotPos + 1);
        }

        searchStr = match.suffix();
    }

    return deps;
}

sol::object ExpressionCache::Evaluate(uint32_t exprId, sol::table& env)
{
    if (exprId >= m_expressions.size())
    {
        LOG_ERROR("[ExpressionCache] Invalid expression ID: {}", exprId);
        return sol::nil;
    }

    CompiledExpression& expr = m_expressions[exprId];

    // Use the caller's table directly as _ENV. Expressions are compiled as
    // "return <expr>", so they cannot assign globals and need no wrapper table;
    // this avoids allocating a fresh environment table on every evaluation.
    lua_State *L = env.lua_state();
    env.push();
    sol::environment funcEnv(L, -1);
    lua_pop(L, 1);
    sol::set_environment(funcEnv, expr.compiled);

    // Call the function
    sol::protected_function_result result = expr.compiled();

    if (!result.valid())
    {
        sol::error err = result;
        std::string message = err.what();
        // Log each distinct failure once; templates re-evaluate every render.
        if (message != expr.lastError)
        {
            LOG_ERROR("[ExpressionCache] Evaluation error for '{}': {}", expr.source, message);
            expr.lastError = std::move(message);
        }
        return sol::nil;
    }

    if (!expr.lastError.empty())
    {
        expr.lastError.clear();
    }
    return result.get<sol::object>();
}

std::string ExpressionCache::ToDisplayString(const sol::object& obj)
{
    if (!obj.valid() || obj.get_type() == sol::type::lua_nil)
    {
        return "";
    }

    switch (obj.get_type())
    {
    case sol::type::string:
        return obj.as<std::string>();
    case sol::type::number:
    {
        // Lua numbers may be integers or floats; print whole numbers without decimals.
        // Range-check before converting so huge values don't overflow (UB).
        const double val = obj.as<double>();
        char buf[64];
        if (std::isfinite(val) && val == std::trunc(val) && std::fabs(val) < 9.0e15)
        {
            std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(val));
        }
        else
        {
            std::snprintf(buf, sizeof(buf), "%.2f", val);
        }
        return buf;
    }
    case sol::type::boolean:
        return obj.as<bool>() ? "true" : "false";
    default:
        return "<object>";
    }
}

std::string ExpressionCache::EvaluateAsString(uint32_t exprId, sol::table& env)
{
    return ToDisplayString(Evaluate(exprId, env));
}

bool ExpressionCache::EvaluateAsBool(uint32_t exprId, sol::table& env)
{
    sol::object obj = Evaluate(exprId, env);

    if (!obj.valid() || obj.get_type() == sol::type::lua_nil)
    {
        return false;
    }

    switch (obj.get_type())
    {
    case sol::type::boolean:
        return obj.as<bool>();
    case sol::type::number:
        // Template truthiness: non-zero is true
        return obj.as<double>() != 0.0;
    case sol::type::string:
        // Non-empty string is true
        return !obj.as<std::string>().empty();
    default:
        break;
    }

    // Any other non-nil value is truthy
    return true;
}

const std::set<std::string>& ExpressionCache::GetDependencies(uint32_t exprId) const
{
    if (exprId >= m_expressions.size())
    {
        return s_emptyDeps;
    }
    return m_expressions[exprId].dependencies;
}

void ExpressionCache::Clear()
{
    m_expressions.clear();
    m_sourceToId.clear();
    m_cacheHits = 0;
    m_cacheMisses = 0;
    LOG_INFO("[ExpressionCache] Cache cleared");
}
