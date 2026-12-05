/**
 * @file TemplateParser.cpp
 * @brief HTML template parser with Vue-like directives (v-if, v-for, {{ }}, @click)
 * @lines ~825
 *
 * Main entry point:
 * - Evaluate() - Full template evaluation with perf instrumentation (line 70, ~80 lines)
 *
 * Core parsing pipeline:
 * - Parse() - Gumbo HTML parse with caching (line 37, ~30 lines)
 * - ProcessNode() - Recursive DOM walker (line 152, ~55 lines)
 * - SerializeElement() - HTML output builder with directive processing (line 210, ~165 lines)
 *
 * Directive handlers:
 * - ProcessVForElement() - v-for list rendering (line 376, ~40 lines)
 * - SerializeElementForIteration() - v-for item template (line 417, ~150 lines)
 * - ProcessInterpolations() - {{ expression }} expansion (line 664, ~25 lines)
 * - ProcessBindClass() - :class="expr" binding (line 692, ~55 lines)
 *
 * Dependencies:
 * - Gumbo: HTML5 parsing (output cached after first parse)
 * - LuaUIState: Expression evaluation (v-if conditions, {{ }} values)
 * - ExpressionCache: Compiled Lua functions (via LuaUIState)
 *
 * Performance:
 * - Baseline: ~3.2ms average (824 lines template)
 * - Budget: 10ms (currently at 32% of budget)
 * - Instrumented: min/max/avg tracking every 100 evaluations
 */

#include "systems/TemplateParser.h"
#include "util/Logger.h"
#include <gumbo.h>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
    bool IsIdentStart(char c)
    {
        return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
    }

    bool IsIdentChar(char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
    }

    std::string_view Trim(std::string_view s)
    {
        size_t start = 0;
        while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])))
            start++;
        size_t end = s.size();
        while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])))
            end--;
        return s.substr(start, end - start);
    }

    bool StartsWith(std::string_view s, std::string_view prefix)
    {
        return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
    }

    /// HTML void elements never get a closing tag.
    bool IsVoidElement(GumboTag tag)
    {
        switch (tag)
        {
        case GUMBO_TAG_AREA:
        case GUMBO_TAG_BASE:
        case GUMBO_TAG_BR:
        case GUMBO_TAG_COL:
        case GUMBO_TAG_EMBED:
        case GUMBO_TAG_HR:
        case GUMBO_TAG_IMG:
        case GUMBO_TAG_INPUT:
        case GUMBO_TAG_LINK:
        case GUMBO_TAG_META:
        case GUMBO_TAG_PARAM:
        case GUMBO_TAG_SOURCE:
        case GUMBO_TAG_TRACK:
        case GUMBO_TAG_WBR:
            return true;
        default:
            return false;
        }
    }

    /// Elements whose text content is raw (not entity-decoded, must not be escaped).
    bool IsRawTextElement(GumboTag tag)
    {
        return tag == GUMBO_TAG_STYLE || tag == GUMBO_TAG_SCRIPT;
    }

    std::string TagName(const GumboElement &element)
    {
        if (element.tag != GUMBO_TAG_UNKNOWN)
        {
            return gumbo_normalized_tagname(element.tag);
        }
        // Custom element: recover the name from the original source text.
        GumboStringPiece piece = element.original_tag;
        gumbo_tag_from_original_text(&piece);
        std::string name(piece.data ? piece.data : "", piece.length);
        for (char &c : name)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return name.empty() ? "div" : name;
    }

    /// Split on commas that are not nested inside (), {}, [] or quotes.
    std::vector<std::string_view> SplitTopLevel(std::string_view s, char separator)
    {
        std::vector<std::string_view> parts;
        int depth = 0;
        char quote = 0;
        size_t start = 0;
        for (size_t i = 0; i < s.size(); i++)
        {
            char c = s[i];
            if (quote)
            {
                if (c == '\\')
                    i++;
                else if (c == quote)
                    quote = 0;
                continue;
            }
            if (c == '\'' || c == '"')
                quote = c;
            else if (c == '(' || c == '{' || c == '[')
                depth++;
            else if (c == ')' || c == '}' || c == ']')
                depth--;
            else if (c == separator && depth == 0)
            {
                parts.push_back(s.substr(start, i - start));
                start = i + 1;
            }
        }
        parts.push_back(s.substr(start));
        return parts;
    }

    /// Render a scalar Lua value as Lua source (for event handler arguments).
    bool ToLuaLiteral(const sol::object &value, std::string &out)
    {
        switch (value.get_type())
        {
        case sol::type::lua_nil:
        case sol::type::none:
            out += "nil";
            return true;
        case sol::type::boolean:
            out += value.as<bool>() ? "true" : "false";
            return true;
        case sol::type::number:
        {
            const double v = value.as<double>();
            char buf[64];
            if (std::isfinite(v) && v == std::trunc(v) && std::fabs(v) < 9.0e15)
                std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(v));
            else
                std::snprintf(buf, sizeof(buf), "%.17g", v);
            out += buf;
            return true;
        }
        case sol::type::string:
        {
            const std::string s = value.as<std::string>();
            out += '"';
            for (char c : s)
            {
                switch (c)
                {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20)
                    {
                        char esc[8];
                        std::snprintf(esc, sizeof(esc), "\\%03d", static_cast<unsigned char>(c));
                        out += esc;
                    }
                    else
                    {
                        out += c;
                    }
                }
            }
            out += '"';
            return true;
        }
        default:
            return false;
        }
    }

    /// Pops a LuaUIState scope when leaving a v-for, even on exceptions.
    struct ScopeGuard
    {
        LuaUIState &state;
        ~ScopeGuard() { state.PopScope(); }
    };
}

TemplateParser::TemplateParser()
{
}

TemplateParser::~TemplateParser()
{
    FreeCachedGumbo();
}

void TemplateParser::FreeCachedGumbo()
{
    if (m_cachedGumboOutput)
    {
        gumbo_destroy_output(&kGumboDefaultOptions, m_cachedGumboOutput);
        m_cachedGumboOutput = nullptr;
    }
}

void TemplateParser::Parse(const std::string &html)
{
    // Gumbo's tree points into the source buffer, so the text must stay alive
    // for as long as the cached output does. Skip re-parsing identical templates.
    if (m_cachedGumboOutput && html == m_template)
    {
        LOG_TRACE_L2("[TemplateParser] Template unchanged, reusing cached parse ({} bytes)", html.size());
        return;
    }

    LOG_TRACE_L2("[TemplateParser] Parsing template ({} bytes) with Gumbo", html.size());

    FreeCachedGumbo();
    m_template = html;
    m_reported.clear();
    m_lastGoodHTML.clear();
    m_cachedGumboOutput = gumbo_parse_with_options(&kGumboDefaultOptions, m_template.data(), m_template.length());

    if (!m_cachedGumboOutput)
    {
        LOG_ERROR("[TemplateParser] Failed to parse HTML with Gumbo");
    }
}

std::string TemplateParser::Evaluate(LuaUIState &state)
{
    auto startTime = std::chrono::high_resolution_clock::now();

    if (!state.IsReady())
    {
        LOG_ERROR("[TemplateParser] Lua state not ready");
        return "";
    }

    if (!m_cachedGumboOutput)
    {
        LOG_TRACE_L2("[TemplateParser] No cached Gumbo output, parsing now");
        m_cachedGumboOutput = gumbo_parse_with_options(&kGumboDefaultOptions, m_template.data(), m_template.length());
        if (!m_cachedGumboOutput)
        {
            LOG_ERROR("[TemplateParser] Failed to parse HTML with Gumbo");
            return "";
        }
    }

    // Reset event handlers for fresh evaluation
    ResetEventHandlers();
    m_loopVariables.clear();

    std::string result;
    result.reserve(m_lastGoodHTML.empty() ? m_template.size() : m_lastGoodHTML.size() + 256);

    try
    {
        RenderNode(m_cachedGumboOutput->root, state, result, false);
        m_lastGoodHTML = result;
    }
    catch (const std::exception &e)
    {
        // A throwing Lua binding must not blank the UI or unwind into the frame loop.
        LOG_ERROR("[TemplateParser] Template evaluation failed: {} (keeping previous output)", e.what());
        m_loopVariables.clear();
        result = m_lastGoodHTML;
    }

    // Performance metrics
    auto endTime = std::chrono::high_resolution_clock::now();
    auto durationUs = std::chrono::duration_cast<std::chrono::microseconds>(endTime - startTime).count();

    m_totalEvaluations++;
    m_totalEvaluationTimeUs += durationUs;
    if (durationUs > m_maxEvaluationTimeUs)
    {
        m_maxEvaluationTimeUs = durationUs;
    }
    if (durationUs < m_minEvaluationTimeUs)
    {
        m_minEvaluationTimeUs = durationUs;
    }

    constexpr int64_t PERF_BUDGET_US = 10000; // 10ms budget
    if (durationUs > PERF_BUDGET_US)
    {
        LOG_WARNING("[TemplateParser] PERF: Evaluate took {}μs (budget: {}μs)", durationUs, PERF_BUDGET_US);
    }
    else
    {
        LOG_TRACE_L2("[TemplateParser] Evaluate took {}μs", durationUs);
    }

    if (m_totalEvaluations % 100 == 0)
    {
        int64_t avgUs = m_totalEvaluationTimeUs / static_cast<int64_t>(m_totalEvaluations);
        LOG_DEBUG("[TemplateParser] Stats after {} evals: avg={}μs, min={}μs, max={}μs",
                  m_totalEvaluations, avgUs, m_minEvaluationTimeUs, m_maxEvaluationTimeUs);
    }

    return result;
}

void TemplateParser::ReportOnce(const std::string &message)
{
    if (m_reported.insert(message).second)
    {
        LOG_WARNING("[TemplateParser] {}", message);
    }
}

void TemplateParser::AppendEscaped(std::string &out, std::string_view text, bool attribute)
{
    size_t runStart = 0;
    for (size_t i = 0; i < text.size(); i++)
    {
        const char *replacement = nullptr;
        switch (text[i])
        {
        case '&': replacement = "&amp;"; break;
        case '<': replacement = "&lt;"; break;
        case '>': replacement = "&gt;"; break;
        case '"':
            if (attribute)
                replacement = "&quot;";
            break;
        default:
            break;
        }
        if (replacement)
        {
            out.append(text.data() + runStart, i - runStart);
            out += replacement;
            runStart = i + 1;
        }
    }
    out.append(text.data() + runStart, text.size() - runStart);
}

void TemplateParser::AppendInterpolated(std::string_view text, LuaUIState &state, std::string &out, bool escape)
{
    size_t pos = 0;
    while (pos < text.size())
    {
        size_t open = text.find("{{", pos);
        size_t close = (open == std::string_view::npos) ? std::string_view::npos : text.find("}}", open + 2);
        if (close == std::string_view::npos)
        {
            break;
        }

        std::string_view literal = text.substr(pos, open - pos);
        if (escape)
            AppendEscaped(out, literal, true);
        else
            out.append(literal);

        std::string_view expression = Trim(text.substr(open + 2, close - open - 2));
        if (!expression.empty())
        {
            std::string value = state.EvaluateAsString(std::string(expression));
            if (escape)
                AppendEscaped(out, value, true);
            else
                out += value;
        }
        pos = close + 2;
    }

    std::string_view rest = text.substr(pos);
    if (escape)
        AppendEscaped(out, rest, true);
    else
        out.append(rest);
}

void TemplateParser::RenderNode(GumboNode *node, LuaUIState &state, std::string &out, bool rawText)
{
    if (!node)
        return;

    switch (node->type)
    {
    case GUMBO_NODE_TEXT:
    case GUMBO_NODE_WHITESPACE:
        AppendInterpolated(node->v.text.text, state, out, !rawText);
        return;
    case GUMBO_NODE_CDATA:
        out += node->v.text.text;
        return;
    case GUMBO_NODE_ELEMENT:
    case GUMBO_NODE_TEMPLATE:
        RenderElement(node, state, out);
        return;
    case GUMBO_NODE_DOCUMENT:
    {
        GumboVector *children = &node->v.document.children;
        for (unsigned int i = 0; i < children->length; i++)
        {
            RenderNode(static_cast<GumboNode *>(children->data[i]), state, out, false);
        }
        return;
    }
    default:
        // Comments are dropped from the output.
        return;
    }
}

void TemplateParser::RenderElement(GumboNode *node, LuaUIState &state, std::string &out)
{
    GumboElement &element = node->v.element;

    // v-if is evaluated in the enclosing scope, before v-for/v-table.
    if (GumboAttribute *vif = gumbo_get_attribute(&element.attributes, "v-if"))
    {
        if (!state.EvaluateCondition(vif->value))
        {
            return;
        }
    }

    if (GumboAttribute *vtable = gumbo_get_attribute(&element.attributes, "v-table"))
    {
        RenderVTable(node, vtable->value, state, out);
        return;
    }

    if (GumboAttribute *vfor = gumbo_get_attribute(&element.attributes, "v-for"))
    {
        RenderVFor(node, vfor->value, state, out);
        return;
    }

    RenderElementBody(node, state, out);
}

void TemplateParser::RenderElementBody(GumboNode *node, LuaUIState &state, std::string &out)
{
    GumboElement &element = node->v.element;

    std::string vModelExpr;
    std::string vHtmlExpr;
    RenderOpenTag(node, state, out, &vModelExpr, &vHtmlExpr);

    if (IsVoidElement(element.tag))
    {
        return;
    }

    if (!vModelExpr.empty() && element.tag == GUMBO_TAG_TEXTAREA)
    {
        AppendEscaped(out, state.EvaluateAsString(vModelExpr), false);
    }
    else if (!vHtmlExpr.empty())
    {
        // v-html is intentionally raw.
        out += state.EvaluateAsString(vHtmlExpr);
    }
    else
    {
        const bool rawText = IsRawTextElement(element.tag);
        GumboVector *children = &element.children;
        for (unsigned int i = 0; i < children->length; i++)
        {
            RenderNode(static_cast<GumboNode *>(children->data[i]), state, out, rawText);
        }
    }

    RenderCloseTag(node, out);
}

void TemplateParser::RenderOpenTag(GumboNode *node, LuaUIState &state, std::string &out,
                                   std::string *vModelExpr, std::string *vHtmlExpr)
{
    GumboElement &element = node->v.element;

    out += '<';
    out += TagName(element);

    // First pass: event handlers, class bindings and other attribute bindings.
    std::string elemId;
    std::map<std::string, std::string> eventHandlers;
    std::string bindClassExpr;
    std::string staticClass;
    bool hasStaticClass = false;
    std::vector<std::pair<std::string, std::string>> boundAttributes; // name → expression
    std::string modelExpr;

    for (unsigned int i = 0; i < element.attributes.length; i++)
    {
        GumboAttribute *attr = static_cast<GumboAttribute *>(element.attributes.data[i]);
        std::string_view name(attr->name);

        std::string_view eventType;
        if (name.size() > 1 && name[0] == '@')
            eventType = name.substr(1);
        else if (StartsWith(name, "v-on:") && name.size() > 5)
            eventType = name.substr(5);

        if (!eventType.empty())
        {
            if (elemId.empty())
            {
                elemId = "event_" + std::to_string(m_nextEventId++);
            }
            eventHandlers[std::string(eventType)] = SubstituteLoopVariables(attr->value);
            continue;
        }

        if (name == ":class" || name == "v-bind:class")
        {
            bindClassExpr = attr->value;
        }
        else if (name == "class")
        {
            staticClass = attr->value;
            hasStaticClass = true;
        }
        else if (name == "v-model")
        {
            modelExpr = attr->value;
        }
        else if (name.size() > 1 && name[0] == ':')
        {
            boundAttributes.emplace_back(std::string(name.substr(1)), attr->value);
        }
        else if (StartsWith(name, "v-bind:") && name.size() > 7)
        {
            boundAttributes.emplace_back(std::string(name.substr(7)), attr->value);
        }
    }

    if (!elemId.empty())
    {
        out += " data-event-id=\"";
        out += elemId;
        out += '"';
        m_eventHandlers[elemId] = std::move(eventHandlers);
    }

    // class = static class + :class result
    std::string finalClass;
    if (hasStaticClass)
    {
        AppendInterpolated(staticClass, state, finalClass, false);
    }
    if (!bindClassExpr.empty())
    {
        std::string dynamicClasses = ProcessBindClass(bindClassExpr, state);
        if (!dynamicClasses.empty())
        {
            if (!finalClass.empty())
                finalClass += ' ';
            finalClass += dynamicClasses;
        }
    }
    auto writeClass = [&]()
    {
        out += " class=\"";
        AppendEscaped(out, finalClass, true);
        out += '"';
    };

    // Second pass: static attributes in source order (class keeps its position).
    for (unsigned int i = 0; i < element.attributes.length; i++)
    {
        GumboAttribute *attr = static_cast<GumboAttribute *>(element.attributes.data[i]);
        std::string_view name(attr->name);

        if (name == "class")
        {
            writeClass();
            continue;
        }
        if (name.empty() || name[0] == '@' || name[0] == ':' || StartsWith(name, "v-"))
        {
            continue; // directives are handled separately
        }

        bool overridden = false;
        for (const auto &bound : boundAttributes)
        {
            if (bound.first == name)
            {
                overridden = true;
                break;
            }
        }
        if (overridden)
        {
            continue;
        }

        out += ' ';
        out += name;
        if (attr->value && attr->value[0] != '\0')
        {
            out += "=\"";
            AppendInterpolated(attr->value, state, out, true);
            out += '"';
        }
    }

    if (!hasStaticClass && !finalClass.empty())
    {
        writeClass();
    }

    // :attr / v-bind:attr — omitted when nil or false, like Vue.
    for (const auto &[name, expression] : boundAttributes)
    {
        sol::object value = state.EvaluateObject(expression);
        if (!value.valid() || value.get_type() == sol::type::lua_nil ||
            (value.get_type() == sol::type::boolean && !value.as<bool>()))
        {
            continue;
        }
        out += ' ';
        out += name;
        out += "=\"";
        AppendEscaped(out, ExpressionCache::ToDisplayString(value), true);
        out += '"';
    }

    // v-model on <input> sets value (unless :value is bound explicitly)
    if (!modelExpr.empty() && element.tag == GUMBO_TAG_INPUT)
    {
        bool valueBound = false;
        for (const auto &bound : boundAttributes)
            valueBound = valueBound || bound.first == "value";
        if (!valueBound)
        {
            out += " value=\"";
            AppendEscaped(out, state.EvaluateAsString(modelExpr), true);
            out += '"';
        }
    }

    out += '>';

    if (vModelExpr)
        *vModelExpr = modelExpr;
    if (vHtmlExpr)
    {
        GumboAttribute *vhtml = gumbo_get_attribute(&element.attributes, "v-html");
        *vHtmlExpr = vhtml ? vhtml->value : "";
    }
}

void TemplateParser::RenderCloseTag(GumboNode *node, std::string &out)
{
    const GumboElement &element = node->v.element;
    if (IsVoidElement(element.tag))
        return;
    out += "</";
    out += TagName(element);
    out += '>';
}

void TemplateParser::RenderVFor(GumboNode *node, const std::string &expression, LuaUIState &state, std::string &out)
{
    // Accept "item in expr", "item of expr", "(item, key) in expr".
    std::string_view expr = Trim(expression);
    size_t splitPos = std::string_view::npos;
    size_t splitLen = 0;
    for (std::string_view keyword : {" in ", " of "})
    {
        size_t p = expr.find(keyword);
        if (p != std::string_view::npos && p < splitPos)
        {
            splitPos = p;
            splitLen = keyword.size();
        }
    }
    if (splitPos == std::string_view::npos)
    {
        ReportOnce("Invalid v-for expression: " + expression);
        return;
    }

    std::string_view lhs = Trim(expr.substr(0, splitPos));
    std::string collectionExpr(Trim(expr.substr(splitPos + splitLen)));
    if (!lhs.empty() && lhs.front() == '(' && lhs.back() == ')')
    {
        lhs = Trim(lhs.substr(1, lhs.size() - 2));
    }
    std::string itemVar;
    std::string keyVar;
    size_t comma = lhs.find(',');
    itemVar = std::string(Trim(lhs.substr(0, comma)));
    if (comma != std::string_view::npos)
    {
        keyVar = std::string(Trim(lhs.substr(comma + 1)));
    }

    auto validIdent = [](const std::string &s)
    {
        if (s.empty() || !IsIdentStart(s[0]))
            return false;
        for (char c : s)
            if (!IsIdentChar(c))
                return false;
        return true;
    };
    if (!validIdent(itemVar) || (!keyVar.empty() && !validIdent(keyVar)) || collectionExpr.empty())
    {
        ReportOnce("Invalid v-for expression: " + expression);
        return;
    }

    sol::object collection = state.EvaluateObject(collectionExpr);
    if (collection.get_type() != sol::type::table)
    {
        if (collection.valid() && collection.get_type() != sol::type::lua_nil)
        {
            ReportOnce("v-for collection is not a table: " + collectionExpr);
        }
        return; // nil collection: render nothing (e.g. list not populated yet)
    }

    sol::table table = collection.as<sol::table>();
    sol::table scope = state.PushScope();
    ScopeGuard guard{state};

    m_loopVariables.push_back({itemVar, sol::nil});
    if (!keyVar.empty())
    {
        m_loopVariables.push_back({keyVar, sol::nil});
    }
    const size_t loopDepth = m_loopVariables.size();

    auto renderItem = [&](const sol::object &key, const sol::object &value)
    {
        scope[itemVar] = value;
        m_loopVariables[loopDepth - (keyVar.empty() ? 1 : 2)].value = value;
        if (!keyVar.empty())
        {
            scope[keyVar] = key;
            m_loopVariables[loopDepth - 1].value = key;
        }
        RenderElementBody(node, state, out);
    };

    const size_t length = table.size();
    if (length > 0)
    {
        // Sequence: iterate in index order (pairs() order is unspecified).
        for (size_t i = 1; i <= length; i++)
        {
            sol::object value = table.raw_get<sol::object>(i);
            renderItem(sol::make_object(state.GetStateTable().lua_state(), static_cast<int64_t>(i)), value);
        }
    }
    else
    {
        for (auto &pair : table)
        {
            renderItem(pair.first, pair.second);
        }
    }

    m_loopVariables.resize(loopDepth - (keyVar.empty() ? 1 : 2));
}

void TemplateParser::RenderVTable(GumboNode *node, const std::string &expression, LuaUIState &state, std::string &out)
{
    sol::object tableDataObj = state.EvaluateObject(expression);
    if (tableDataObj.get_type() != sol::type::table)
    {
        ReportOnce("v-table data not found or not a table: " + expression);
        return;
    }

    sol::table tableData = tableDataObj.as<sol::table>();

    sol::object columnsObj = tableData["columns"];
    if (columnsObj.get_type() != sol::type::table)
        columnsObj = tableData["headers"];

    sol::object rowsObj = tableData["rows"];
    if (rowsObj.get_type() != sol::type::table)
        rowsObj = tableData["data"];

    if (columnsObj.get_type() != sol::type::table || rowsObj.get_type() != sol::type::table)
    {
        ReportOnce("v-table requires 'columns' (or 'headers') and 'rows' (or 'data') arrays: " + expression);
        return;
    }

    sol::table columns = columnsObj.as<sol::table>();
    sol::table rows = rowsObj.as<sol::table>();

    RenderOpenTag(node, state, out, nullptr, nullptr);

    out += "<thead><tr>";
    for (size_t c = 1, n = columns.size(); c <= n; c++)
    {
        out += "<th>";
        AppendEscaped(out, ExpressionCache::ToDisplayString(columns.raw_get<sol::object>(c)), false);
        out += "</th>";
    }
    out += "</tr></thead><tbody>";

    for (size_t r = 1, n = rows.size(); r <= n; r++)
    {
        sol::object rowObj = rows.raw_get<sol::object>(r);
        if (rowObj.get_type() != sol::type::table)
            continue;

        sol::table row = rowObj.as<sol::table>();
        out += "<tr>";
        for (size_t c = 1, m = row.size(); c <= m; c++)
        {
            out += "<td>";
            AppendEscaped(out, ExpressionCache::ToDisplayString(row.raw_get<sol::object>(c)), false);
            out += "</td>";
        }
        out += "</tr>";
    }
    out += "</tbody>";

    RenderCloseTag(node, out);
}

std::string TemplateParser::ProcessBindClass(const std::string &expr, LuaUIState &state)
{
    std::string_view trimmed = Trim(expr);
    if (trimmed.empty())
        return "";

    if (trimmed.front() != '{')
    {
        // Lua expression, e.g. 'item' .. (selected and ' selected' or '')
        return state.EvaluateAsString(std::string(trimmed));
    }

    // Object syntax: {active: cond, 'is-disabled': cond2}
    std::string result;
    std::string_view body = trimmed.substr(1, trimmed.size() - (trimmed.back() == '}' ? 2 : 1));
    for (std::string_view entry : SplitTopLevel(body, ','))
    {
        entry = Trim(entry);
        if (entry.empty())
            continue;

        // Key ends at the first ':' outside quotes.
        size_t colon = std::string_view::npos;
        char quote = 0;
        for (size_t i = 0; i < entry.size(); i++)
        {
            char c = entry[i];
            if (quote)
            {
                if (c == quote)
                    quote = 0;
            }
            else if (c == '\'' || c == '"')
                quote = c;
            else if (c == ':')
            {
                colon = i;
                break;
            }
        }
        if (colon == std::string_view::npos)
        {
            ReportOnce("Invalid :class entry '" + std::string(entry) + "' in " + expr);
            continue;
        }

        std::string_view key = Trim(entry.substr(0, colon));
        std::string condition(Trim(entry.substr(colon + 1)));
        if (key.size() >= 2 && (key.front() == '\'' || key.front() == '"') && key.back() == key.front())
        {
            key = key.substr(1, key.size() - 2);
        }
        if (key.empty() || condition.empty())
            continue;

        if (state.EvaluateCondition(condition))
        {
            if (!result.empty())
                result += ' ';
            result += key;
        }
    }
    return result;
}

std::string TemplateParser::SubstituteLoopVariables(const std::string &expr) const
{
    if (m_loopVariables.empty())
    {
        return expr;
    }

    std::string out;
    out.reserve(expr.size() + 16);
    char quote = 0;
    size_t i = 0;
    while (i < expr.size())
    {
        char c = expr[i];
        if (quote)
        {
            out += c;
            if (c == '\\' && i + 1 < expr.size())
            {
                out += expr[++i];
            }
            else if (c == quote)
            {
                quote = 0;
            }
            i++;
            continue;
        }
        if (c == '\'' || c == '"')
        {
            quote = c;
            out += c;
            i++;
            continue;
        }

        const bool boundary = (i == 0) || (!IsIdentChar(expr[i - 1]) && expr[i - 1] != '.' && expr[i - 1] != ':' && expr[i - 1] != '$');
        if (!IsIdentStart(c) || !boundary)
        {
            out += c;
            i++;
            continue;
        }

        // Read an identifier chain: root(.field)*
        size_t start = i;
        std::vector<std::string> parts;
        while (true)
        {
            size_t identStart = i;
            while (i < expr.size() && IsIdentChar(expr[i]))
                i++;
            parts.emplace_back(expr.substr(identStart, i - identStart));
            if (i + 1 < expr.size() && expr[i] == '.' && IsIdentStart(expr[i + 1]))
            {
                i++;
                continue;
            }
            break;
        }

        const LoopVariable *variable = nullptr;
        for (auto it = m_loopVariables.rbegin(); it != m_loopVariables.rend(); ++it)
        {
            if (it->name == parts[0])
            {
                variable = &*it;
                break;
            }
        }

        bool substituted = false;
        if (variable)
        {
            sol::object value = variable->value;
            for (size_t p = 1; p < parts.size(); p++)
            {
                if (value.get_type() != sol::type::table)
                {
                    value = sol::object();
                    break;
                }
                value = value.as<sol::table>()[parts[p]];
            }
            // Leave method calls (entity:name()) and table values untouched.
            const bool methodCall = i < expr.size() && expr[i] == ':';
            if (!methodCall)
            {
                substituted = ToLuaLiteral(value, out);
            }
        }
        if (!substituted)
        {
            out.append(expr, start, i - start);
        }
    }
    return out;
}
