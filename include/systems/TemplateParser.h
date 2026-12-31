/**
 * @file TemplateParser.h
 * @brief HTML template parser with Vue-style directive support
 *
 * Directives supported: v-if, v-for, {{ }}, @click, :class
 * Performance: ~3.2ms avg (Tetris), 10ms budget
 * Implementation: See src/systems/TemplateParser.cpp
 */

#pragma once

#include "systems/LuaUIState.h"
#include <string>
#include <string_view>
#include <vector>
#include <map>
#include <set>
#include <cstdint>
#include <climits>

// Forward declare gumbo types
struct GumboInternalNode;
typedef struct GumboInternalNode GumboNode;
struct GumboInternalOutput;
typedef struct GumboInternalOutput GumboOutput;

/**
 * @brief HTML5 template parser with Vue.js-inspired directives
 *
 * Parses HTML templates and evaluates declarative directives using Lua state.
 * Uses Gumbo HTML5 parser for robust DOM processing.
 *
 * **Supported directives:**
 * - `{{ expression }}` - Text/attribute interpolation (Lua expression, HTML-escaped)
 * - `v-if="condition"` - Conditional rendering (boolean expressions)
 * - `v-for="item in collection"` / `v-for="(item, key) in collection"` - List iteration.
 *   Arrays iterate in order and `key` is the Lua index (1-based); other tables use pairs().
 *   Every directive works inside a loop, including nested v-for.
 * - `v-table="expr"` - Generates thead/tbody from {columns=..., rows=...}
 * - `v-html="expr"` - Inserts the result as raw (unescaped) HTML
 * - `v-model="expr"` - Sets value on <input>, content on <textarea>
 * - `:class` / `v-bind:class` - Object syntax `{active: cond, 'is-on': cond}` or a Lua expression
 * - `:attr` / `v-bind:attr` - Binds any attribute; omitted when the value is nil or false
 * - `@event` / `v-on:event` - Event handlers (loop variables are substituted as Lua literals)
 *
 * **Implementation:**
 * - Parse() builds and caches the DOM tree using the Gumbo parser
 * - Evaluate() walks the DOM depth-first into a single output buffer
 * - v-for loop variables live in a Lua scope (LuaUIState::PushScope) chained to the state table
 *
 * **Usage example:**
 * @code
 * TemplateParser parser;
 * LuaUIState state;
 * state.LoadStateFile("../res/ui/state/game.lua");
 *
 * std::string html = R"(
 *   <div v-if="showPlayers">
 *     <div v-for="player in players" class="player">
 *       {{player.name}}: {{player.score}} points
 *     </div>
 *   </div>
 * )";
 *
 * parser.Parse(html);
 * std::string rendered = parser.Evaluate(state);
 * @endcode
 *
 * @note Not thread-safe; use from the main thread (it evaluates Lua)
 * @see docs/architecture/UI_SYSTEM.md for directive syntax reference
 */
class TemplateParser {
public:
    using EventHandlerMap = std::map<std::string, std::map<std::string, std::string>>;

    TemplateParser();
    ~TemplateParser();

    // Owns the cached Gumbo tree; copying would double-free it.
    TemplateParser(const TemplateParser&) = delete;
    TemplateParser& operator=(const TemplateParser&) = delete;

    /**
     * @brief Parse HTML template and build DOM tree
     * @param html Raw HTML string with directives
     * @note Re-parses only when the template text changes
     */
    void Parse(const std::string& html);

    /**
     * @brief Evaluate all directives using Lua state
     * @param state LuaUIState containing data for expressions
     * @return Rendered HTML string with directives evaluated
     * @note If evaluation throws, the error is logged and the last good output is returned
     */
    std::string Evaluate(LuaUIState& state);

    /// Name of the attribute that MarkSources() writes
    static constexpr const char *SourceMark = "data-source";

    /**
     * @brief Write on every element where its tag starts in the template, in bytes (`data-source="120"`)
     *
     * For tools that go from the picture back to the code. Elements that come from one line of a v-for have the same
     * place; those that a v-html or v-table makes have none.
     */
    void MarkSources(bool on) { m_marksSources = on; }

    /**
     * @brief Get event handlers extracted from @event directives
     * @return Map of element ID → {eventType → handlerExpression}
     * @note Populated during Evaluate() when @click, @mouseover, etc. are found
     */
    const EventHandlerMap& GetEventHandlers() const {
        return m_eventHandlers;
    }

    /**
     * @brief Reset event handlers and ID counter
     */
    void ResetEventHandlers() {
        m_eventHandlers.clear();
        m_nextEventId = 0;
    }

    /**
     * @brief Escape text for HTML output
     * @param out Destination buffer (appended to)
     * @param text Raw text
     * @param attribute true to also escape double quotes (attribute values)
     */
    static void AppendEscaped(std::string& out, std::string_view text, bool attribute);

private:
    /// A v-for loop variable visible to event handler substitution.
    struct LoopVariable {
        std::string name;
        sol::object value;
    };

    void RenderNode(GumboNode* node, LuaUIState& state, std::string& out, bool rawText);
    void RenderElement(GumboNode* node, LuaUIState& state, std::string& out);
    void RenderElementBody(GumboNode* node, LuaUIState& state, std::string& out);
    void RenderOpenTag(GumboNode* node, LuaUIState& state, std::string& out,
                       std::string* vModelExpr, std::string* vHtmlExpr);
    void RenderCloseTag(GumboNode* node, std::string& out);
    void RenderVFor(GumboNode* node, const std::string& expression, LuaUIState& state, std::string& out);
    void RenderVTable(GumboNode* node, const std::string& expression, LuaUIState& state, std::string& out);

    /// Append text with {{ }} expressions evaluated; escapes static and dynamic parts when escape is true.
    void AppendInterpolated(std::string_view text, LuaUIState& state, std::string& out, bool escape);

    /// Evaluate :class (object syntax or Lua expression) to a space-separated class list.
    std::string ProcessBindClass(const std::string& expr, LuaUIState& state);

    /// Replace loop-variable references (e.g. entity.id) in a handler with Lua literals.
    std::string SubstituteLoopVariables(const std::string& expr) const;

    /// Log a template problem once per distinct message (renders repeat every frame).
    void ReportOnce(const std::string& message);

    void FreeCachedGumbo();

    std::string m_template;                   ///< Template text that m_cachedGumboOutput was parsed from
    GumboOutput* m_cachedGumboOutput = nullptr; ///< Cached parsed DOM tree
    bool m_marksSources = false;              ///< See MarkSources()
    std::string m_lastGoodHTML;               ///< Last successful Evaluate() output

    EventHandlerMap m_eventHandlers;          ///< elementId → {eventType → handlerExpression}
    uint32_t m_nextEventId = 0;               ///< Counter for generated data-event-id values
    std::vector<LoopVariable> m_loopVariables; ///< Active v-for variables, innermost last
    std::set<std::string> m_reported;         ///< Messages already logged by ReportOnce()

    // === Performance metrics ===

    uint64_t m_totalEvaluations = 0;                        ///< Total number of Evaluate() calls
    int64_t m_totalEvaluationTimeUs = 0;                    ///< Cumulative evaluation time in microseconds
    int64_t m_maxEvaluationTimeUs = 0;                      ///< Slowest evaluation in microseconds
    int64_t m_minEvaluationTimeUs = INT64_MAX;              ///< Fastest evaluation in microseconds

public:
    /**
     * @brief Get performance statistics
     * @return Struct with evaluation counts and timings
     */
    struct PerfStats {
        uint64_t totalEvaluations;
        int64_t avgTimeUs;
        int64_t minTimeUs;
        int64_t maxTimeUs;
    };

    PerfStats GetPerfStats() const {
        return {
            m_totalEvaluations,
            m_totalEvaluations > 0 ? m_totalEvaluationTimeUs / static_cast<int64_t>(m_totalEvaluations) : 0,
            m_minEvaluationTimeUs == INT64_MAX ? 0 : m_minEvaluationTimeUs,
            m_maxEvaluationTimeUs
        };
    }

    /**
     * @brief Reset performance statistics
     */
    void ResetPerfStats() {
        m_totalEvaluations = 0;
        m_totalEvaluationTimeUs = 0;
        m_maxEvaluationTimeUs = 0;
        m_minEvaluationTimeUs = INT64_MAX;
    }
};
