/** @file UIPage.cpp Runs a UI page without its game, finds its mistakes, and picks values that show one of its screens. */
#include "editor/UIPage.h"

#include "controllers/ScriptManager.h"
#include "systems/LuaUIState.h"
#include "systems/ReactiveUI.h"
#include "util/SourceText.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <tuple>

namespace
{
    constexpr int kMostSteps = 5'000'000;   ///< Of Lua while it reads a state file. A loop without an end stops there.
    constexpr size_t kMostTries = 4096;     ///< Of values, to show a screen
    constexpr size_t kLongestName = 40;     ///< Of a comment that names a screen
    constexpr const char *kSample = "Text"; ///< For a text that a screen needs

    bool IsNameStart(char c)
    {
        return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
    }

    bool IsNamePart(char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
    }

    std::string FileName(const std::string &path)
    {
        return std::filesystem::path(path).filename().generic_string();
    }

    /// Texts in quotes in a piece of Lua, and the rest of it with those left out
    std::pair<std::vector<std::string>, std::string> SplitTexts(const std::string &lua)
    {
        std::vector<std::string> texts;
        std::string rest;
        for (size_t i = 0; i < lua.size(); ++i)
        {
            const size_t end = lua[i] == '\'' || lua[i] == '"' ? lua.find(lua[i], i + 1) : std::string::npos;
            if (end == std::string::npos)
            {
                rest += lua[i];
                continue;
            }
            texts.push_back(lua.substr(i + 1, end - i - 1));
            rest += ' ';
            i = end;
        }
        return {texts, rest};
    }

    /// Names in a piece of Lua, with what comes before their dots: `data.score`, `item.name`
    std::vector<std::string> Names(const std::string &lua)
    {
        std::vector<std::string> names;
        const std::string rest = SplitTexts(lua).second;
        for (size_t i = 0; i < rest.size();)
        {
            if (!IsNameStart(rest[i]) || (i > 0 && (IsNamePart(rest[i - 1]) || rest[i - 1] == '.' || rest[i - 1] == ':')))
            {
                ++i;
                continue;
            }
            const size_t start = i;
            while (i < rest.size() && (IsNamePart(rest[i]) || (rest[i] == '.' && i + 1 < rest.size() && IsNameStart(rest[i + 1])))) ++i;
            names.push_back(rest.substr(start, i - start));
        }
        return names;
    }

    std::vector<double> Numbers(const std::string &lua)
    {
        std::vector<double> numbers;
        const std::string rest = SplitTexts(lua).second;
        for (size_t i = 0; i < rest.size(); ++i)
        {
            if (std::isdigit(static_cast<unsigned char>(rest[i])) && (i == 0 || !IsNamePart(rest[i - 1])))
            {
                char *end = nullptr;
                numbers.push_back(std::strtod(rest.c_str() + i, &end));
                i = static_cast<size_t>(end - rest.c_str());
            }
        }
        return numbers;
    }

    /// Where `name =` stands in a text, for the order that the file has. Lua's tables have none.
    size_t PlaceOf(const std::string &name, const std::string &text)
    {
        const std::string last = name.substr(name.rfind('.') + 1);
        for (size_t at = text.find(last); at != std::string::npos; at = text.find(last, at + 1))
        {
            size_t after = at + last.size();
            while (after < text.size() && (text[after] == ' ' || text[after] == '\t')) ++after;
            if ((at == 0 || !IsNamePart(text[at - 1])) && after < text.size() && text[after] == '=')
            {
                return at;
            }
        }
        return std::string::npos;
    }

    bool IsScalar(const sol::object &value)
    {
        const auto type = value.get_type();
        return type == sol::type::boolean || type == sol::type::number || type == sol::type::string;
    }

    /// Paths of the numbers, texts and switches in a table, also inside of others
    void ListValues(const sol::table &table, const std::string &before, std::vector<std::string> &paths)
    {
        for (const auto &[key, value] : table)
        {
            if (key.get_type() != sol::type::string)
            {
                continue; // A list
            }
            const std::string path = before + key.as<std::string>();
            if (IsScalar(value))
            {
                paths.push_back(path);
            }
            else if (value.get_type() == sol::type::table && std::count(path.begin(), path.end(), '.') < 3)
            {
                ListValues(value.as<sol::table>(), path + ".", paths);
            }
        }
    }

    sol::table Copy(const sol::table &table, int depth = 0)
    {
        sol::table copy = ScriptManager::GetInstance().GetLuaState().create_table();
        for (const auto &[key, value] : table)
        {
            copy[key] = value.get_type() == sol::type::table && depth < 4 ? sol::object(Copy(value.as<sol::table>(), depth + 1)) : value;
        }
        return copy;
    }

    /// Ends Lua that runs for too long, for as long as this lives.
    struct StepLimit
    {
        lua_State *lua;
        explicit StepLimit(lua_State *state) : lua(state)
        {
            lua_sethook(lua, [](lua_State *running, lua_Debug *where)
            {
                lua_getinfo(running, "Sl", where);
                luaL_error(running, "%s:%d: This never ends.", where->short_src, where->currentline);
            }, LUA_MASKCOUNT, kMostSteps);
        }
        ~StepLimit() { lua_sethook(lua, nullptr, 0, 0); }
    };

    /// Lua's message about a piece of the page, without its `[string "..."]:1:`
    std::string WithoutPlace(const std::string &message)
    {
        const size_t place = message.find("]:");
        const size_t text = place == std::string::npos ? place : message.find(": ", place);
        return text == std::string::npos ? message : message.substr(text + 2);
    }
}

UIPage::UIPage()
{
    m_parser.MarkSources(true);
}

UIPage::~UIPage() = default;

void UIPage::Open(const Files &files)
{
    Close();
    m_files = files;
    Reload();
}

void UIPage::Close()
{
    m_files = {};
    m_stateText.clear();
    m_state.reset();
    m_start = sol::table();
    m_changed.clear();
    m_parser.Parse("");
    m_page = {};
    m_style.clear();
    m_code.reset();
    m_template.reset();
    m_conditions.clear();
    m_mistakes.clear();
    m_html.clear();
    m_behind = false;
}

bool UIPage::HasFile(const std::string &path) const
{
    return IsOpen() && (path == m_files.html || path == m_files.css || path == m_files.lua);
}

std::vector<CodeMistake> UIPage::GetMistakes(const std::string &path) const
{
    const auto found = m_mistakes.find(path);
    return found != m_mistakes.end() ? found->second : std::vector<CodeMistake>();
}

void UIPage::Reload()
{
    m_mistakes.clear();
    const auto read = [this](const std::string &path)
    {
        try
        {
            return SourceText::Read(path);
        }
        catch (const std::exception &error)
        {
            m_mistakes[path].push_back({0, error.what()});
            return std::string();
        }
    };
    const std::string html = read(m_files.html);
    const std::string css = read(m_files.css);
    ReadState(read(m_files.lua));

    PageSource page = PageSource::Read(html);
    StyleSource style = StyleSource::Read(css);
    auto &htmlMistakes = m_mistakes[m_files.html];
    auto &cssMistakes = m_mistakes[m_files.css];
    htmlMistakes.insert(htmlMistakes.end(), page.mistakes.begin(), page.mistakes.end());
    cssMistakes.insert(cssMistakes.end(), style.mistakes.begin(), style.mistakes.end());
    if (css.empty() && cssMistakes.empty())
    {
        cssMistakes.push_back({1, "A game doesn't start with an empty style file."});
    }
    if (page.mistakes.empty() && html.find("</head>") == std::string::npos && html.find("CSS_PLACEHOLDER") == std::string::npos)
    {
        htmlMistakes.push_back({1, "The page needs a <head> with an end, where the engine puts its style."});
    }

    m_behind = !m_state || !htmlMistakes.empty() || !cssMistakes.empty() || !m_mistakes[m_files.lua].empty();
    if (!style.warnings.empty() && !GetHTML().empty() && SourceText::HasDraft(m_files.css))
    {
        m_behind = true; // Somebody is typing that line. The page would jump for each letter until its ; is there.
    }
    if (m_state && htmlMistakes.empty() && cssMistakes.empty() && !m_behind)
    {
        m_template = std::make_shared<const std::string>(ReactiveUI::LoadTemplateFromFiles(m_files.html, m_files.css));
        m_parser.Parse(*m_template);
        const auto plain = [](std::string text)
        {
            text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
            return text;
        };
        m_code = std::make_shared<const PageCode>(PageCode::Read(plain(html), plain(css)));
        m_page = page;
        m_style = css;
        FindConditions();
        Render();
    }
    // These leave a gap in the page, not a broken page, so a saved file with them still shows.
    cssMistakes.insert(cssMistakes.end(), style.warnings.begin(), style.warnings.end());
    if (m_state)
    {
        CheckLua(page);
    }
}

UIPage::Places UIPage::GetPlaces() const
{
    // Used on the thread that draws the page, while this one may be at the next text already.
    return [code = m_code, page = m_template](size_t mark) { return code->FromTemplate(*page, mark); };
}

void UIPage::ReadState(const std::string &text)
{
    if (m_state && text == m_stateText)
    {
        return;
    }
    auto &mistakes = m_mistakes[m_files.lua];
    if (!mistakes.empty())
    {
        return; // There is no file.
    }
    const std::string name = FileName(m_files.lua);
    auto state = std::make_shared<LuaUIState>();
    bool loaded = false;
    {
        const StepLimit limit(ScriptManager::GetInstance().GetLuaState());
        loaded = state->LoadStateText(text, name);
    }
    if (!loaded || state->GetStateTable().get<sol::object>("data").get_type() != sol::type::table)
    {
        std::string message = loaded ? "The table needs a table named data." : state->GetError();
        int line = 0;
        if (const size_t place = message.find(name + ":"); place != std::string::npos)
        {
            char *end = nullptr;
            const std::string from = message.substr(place + name.size() + 1);
            line = static_cast<int>(std::strtol(from.c_str(), &end, 10));
            message = from.substr(static_cast<size_t>(end - from.c_str()));
            message.erase(0, message.find_first_not_of(": "));
        }
        mistakes.push_back({line, message.substr(0, message.find('\n'))});
        return;
    }
    m_state = state;
    m_stateText = text;
    m_start = Copy(GetData());
    // Those that no longer fit what the file has are gone.
    for (auto change = m_changed.begin(); change != m_changed.end();)
    {
        const auto start = Get(m_start, change->first);
        if (start.get_type() != change->second.get_type())
        {
            change = m_changed.erase(change);
            continue;
        }
        Set(change->first, change->second);
        ++change;
    }
}

void UIPage::CheckLua(const PageSource &page)
{
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    auto &mistakes = m_mistakes[m_files.html];
    const std::string file = FileName(m_files.lua);
    std::set<std::string> known;
    for (const auto &[key, value] : GetData())
    {
        if (key.get_type() == sol::type::string)
        {
            known.insert(key.as<std::string>());
        }
    }
    for (const auto &expression : page.expressions)
    {
        if (expression.text.empty())
        {
            mistakes.push_back({expression.line, "There is nothing to show between the quotes or braces."});
            continue;
        }
        const sol::load_result compiled = lua.load("return " + expression.text);
        if (!compiled.valid())
        {
            const sol::error error = compiled;
            mistakes.push_back({expression.line, WithoutPlace(error.what())});
            continue;
        }
        for (const auto &name : Names(expression.text))
        {
            const std::string field = name.rfind("data.", 0) == 0 ? name.substr(5, name.find('.', 5) - 5) : "";
            if (!field.empty() && known.count(field) == 0)
            {
                mistakes.push_back({expression.line, file + " has no " + field + " in its data."});
            }
        }
    }
    const sol::object methods = m_state->GetStateTable()["methods"];
    for (const auto &handler : page.handlers)
    {
        const std::string name = handler.text.substr(0, handler.text.find('('));
        if (name.empty() || methods.get_type() != sol::type::table ||
            methods.as<sol::table>()[name].get_type() != sol::type::function)
        {
            mistakes.push_back({handler.line, file + " has no " + (name.empty() ? "name to run here" : name + " in its methods") + "."});
        }
    }
    std::stable_sort(mistakes.begin(), mistakes.end(),
                     [](const CodeMistake &a, const CodeMistake &b) { return a.line < b.line; });
}

void UIPage::FindConditions()
{
    m_conditions.clear();
    std::vector<bool> inside; ///< Whether an element is in a loop or has a condition around or on it
    for (const auto &element : m_page.elements)
    {
        const auto *condition = element.Find("v-if");
        const bool within = element.parent >= 0 && inside[static_cast<size_t>(element.parent)];
        inside.push_back(within || condition || element.Find("v-for"));
        if (within || !condition)
        {
            continue;
        }
        const auto *id = element.Find("id");
        const auto *classes = element.Find("class");
        const std::string first = classes ? classes->value.substr(0, classes->value.find(' ')) : "";
        const bool named = !element.comment.empty() && element.comment.size() <= kLongestName &&
                           element.comment.find('\n') == std::string::npos;
        Condition found;
        found.text = condition->value;
        found.layer = first.empty() ? 0 : StyleSource::LayerOf(m_style, first);
        found.screen.name = named ? element.comment : id ? id->value : !first.empty() ? first : element.tag;
        found.screen.line = element.line;
        m_conditions.push_back(found);
    }
}

void UIPage::Render()
{
    m_html = m_parser.Evaluate(*m_state);
}

sol::table UIPage::GetData() const
{
    return m_state->GetStateTable()["data"];
}

sol::object UIPage::Get(const sol::table &data, const std::string &path) const
{
    sol::table table = data;
    size_t start = 0;
    for (size_t dot = path.find('.'); dot != std::string::npos; start = dot + 1, dot = path.find('.', start))
    {
        const sol::object inner = table[path.substr(start, dot - start)];
        if (inner.get_type() != sol::type::table)
        {
            return sol::make_object(table.lua_state(), sol::lua_nil);
        }
        table = inner.as<sol::table>();
    }
    return table[path.substr(start)];
}

void UIPage::Set(const std::string &path, const sol::object &value)
{
    const size_t dot = path.rfind('.');
    const sol::object owner = dot == std::string::npos ? sol::object(GetData()) : Get(GetData(), path.substr(0, dot));
    if (owner.get_type() == sol::type::table)
    {
        owner.as<sol::table>()[path.substr(dot == std::string::npos ? 0 : dot + 1)] = value;
    }
}

std::vector<std::string> UIPage::NamesIn(const std::string &expression) const
{
    std::vector<std::string> names;
    for (std::string name : Names(expression))
    {
        name = name.rfind("data.", 0) == 0 ? name.substr(5) : name;
        if (IsScalar(Get(m_start, name)))
        {
            names.push_back(name);
        }
    }
    return names;
}

std::vector<UIPage::Screen> UIPage::GetScreens() const
{
    std::vector<Screen> screens;
    for (const auto &condition : m_conditions)
    {
        screens.push_back(condition.screen);
        screens.back().shown = m_state->EvaluateCondition(condition.text);
    }
    return screens;
}

bool UIPage::ShowScreen(size_t index)
{
    if (index >= m_conditions.size())
    {
        return false;
    }
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    struct Choice
    {
        std::string name;
        std::vector<sol::object> values; ///< The one it has now comes first
    };
    std::vector<Choice> choices;
    size_t tries = 1;
    const auto consider = [&](const Condition &condition)
    {
        for (const auto &name : NamesIn(condition.text))
        {
            if (std::any_of(choices.begin(), choices.end(), [&](const Choice &choice) { return choice.name == name; }))
            {
                continue;
            }
            Choice choice{name, {Get(GetData(), name)}};
            const auto add = [&](const sol::object &value)
            {
                if (std::none_of(choice.values.begin(), choice.values.end(), [&](const sol::object &other)
                                 { return SettingControl::TextOf(other) == SettingControl::TextOf(value); }))
                {
                    choice.values.push_back(value);
                }
            };
            add(Get(m_start, name));
            const auto type = choice.values[0].get_type();
            for (const auto &other : m_conditions)
            {
                const auto names = NamesIn(other.text);
                if (std::find(names.begin(), names.end(), name) == names.end())
                {
                    continue;
                }
                for (const auto &text : SplitTexts(other.text).first)
                {
                    if (type == sol::type::string) add(sol::make_object(lua, text));
                }
                for (const double number : Numbers(other.text))
                {
                    for (const double by : {0.0, 1.0, -1.0})
                    {
                        if (type == sol::type::number) add(sol::make_object(lua, number + by));
                    }
                }
            }
            if (type == sol::type::boolean)
            {
                add(sol::make_object(lua, true));
                add(sol::make_object(lua, false));
            }
            else if (type == sol::type::string)
            {
                add(sol::make_object(lua, std::string()));
                add(sol::make_object(lua, std::string(kSample)));
            }
            else
            {
                add(sol::make_object(lua, 0));
                add(sol::make_object(lua, 1));
            }
            if (tries * choice.values.size() <= kMostTries)
            {
                tries *= choice.values.size();
                choices.push_back(choice);
            }
        }
    };
    // What the screen itself needs comes first, then what hides the others.
    consider(m_conditions[index]);
    for (const auto &condition : m_conditions)
    {
        consider(condition);
    }

    // How many screens lie over it, how many others show, and how much changes
    using Cost = std::tuple<int, int, int>;
    std::optional<Cost> least;
    size_t best = 0;
    const auto take = [&](size_t number)
    {
        int changes = 0;
        for (const auto &choice : choices)
        {
            const size_t value = number % choice.values.size();
            number /= choice.values.size();
            Set(choice.name, choice.values[value]);
            changes += value != 0 ? 1 : 0;
        }
        return changes;
    };
    for (size_t number = 0; number < tries; ++number)
    {
        const int changes = take(number);
        if (!m_state->EvaluateCondition(m_conditions[index].text))
        {
            continue;
        }
        int over = 0, others = 0;
        for (size_t i = 0; i < m_conditions.size(); ++i)
        {
            if (i != index && m_state->EvaluateCondition(m_conditions[i].text))
            {
                ++others;
                over += m_conditions[i].layer > m_conditions[index].layer ? 1 : 0;
            }
        }
        const Cost cost{over, others, changes};
        if (!least || cost < *least)
        {
            least = cost;
            best = number;
        }
    }
    take(best); // Without one that works, this is how it was.
    for (const auto &choice : choices)
    {
        const auto now = Get(GetData(), choice.name);
        if (SettingControl::TextOf(now) == SettingControl::TextOf(Get(m_start, choice.name)))
        {
            m_changed.erase(choice.name);
        }
        else
        {
            m_changed[choice.name] = now;
        }
    }
    Render();
    return least.has_value();
}

std::vector<EditorSetting> UIPage::GetValues() const
{
    std::vector<EditorSetting> settings;
    if (!m_state)
    {
        return settings;
    }
    std::set<std::string> used, deciding;
    for (const auto &expression : m_page.expressions)
    {
        for (const auto &name : NamesIn(expression.text))
        {
            used.insert(name);
            if (expression.decides)
            {
                deciding.insert(name);
            }
        }
    }
    std::vector<std::string> paths;
    ListValues(m_start, "", paths);
    std::sort(paths.begin(), paths.end(), [this](const std::string &a, const std::string &b)
    {
        return std::make_pair(PlaceOf(a, m_stateText), a) < std::make_pair(PlaceOf(b, m_stateText), b);
    });
    for (const auto &path : paths)
    {
        if (used.count(path) == 0)
        {
            continue;
        }
        const auto value = Get(GetData(), path);
        SettingControl control;
        control.key = path;
        control.label = path;
        control.group = deciding.count(path) != 0 ? "What shows" : "Values";
        if (value.get_type() == sol::type::boolean)
        {
            control.kind = SettingControl::Kind::Choice;
            control.options = {{"true", "true"}, {"false", "false"}};
        }
        settings.push_back(EditorSetting::Of(control, SettingControl::TextOf(value), m_changed.count(path) != 0));
    }
    // Groups stay in one order, whatever the file has first.
    std::stable_sort(settings.begin(), settings.end(), [](const EditorSetting &a, const EditorSetting &b)
    {
        return a.control.group == "What shows" && b.control.group != "What shows";
    });
    return settings;
}

bool UIPage::SetValue(const std::string &key, const std::optional<std::string> &value, std::string &error)
{
    if (!m_state)
    {
        return false;
    }
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    const auto start = Get(m_start, key);
    sol::object changed = start;
    if (value && start.get_type() == sol::type::boolean)
    {
        changed = sol::make_object(lua, *value == "true");
    }
    else if (value && start.get_type() == sol::type::number)
    {
        char *end = nullptr;
        const double number = std::strtod(value->c_str(), &end);
        if (value->empty() || *end != '\0' || !std::isfinite(number))
        {
            error = key + " needs a number.";
            return false;
        }
        // A whole number stays one: Lua would show 5.0 otherwise.
        changed = number == std::floor(number) && std::fabs(number) < 1e15 ? sol::make_object(lua, static_cast<long long>(number))
                                                                          : sol::make_object(lua, number);
    }
    else if (value)
    {
        changed = sol::make_object(lua, *value);
    }
    if (SettingControl::TextOf(changed) == SettingControl::TextOf(start))
    {
        m_changed.erase(key);
        changed = start;
    }
    else
    {
        m_changed[key] = changed;
    }
    Set(key, changed);
    Render();
    return true;
}
