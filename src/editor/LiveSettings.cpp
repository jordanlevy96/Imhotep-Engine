/** @file LiveSettings.cpp Controls for the values of an object in the game that plays. */
#include "editor/LiveSettings.h"

#include <set>

std::vector<EditorSetting> LiveSettings::Get(const LiveValues::List &values, const std::vector<SettingControl> &offered,
                                             const std::map<std::string, std::string> &changed)
{
    std::vector<EditorSetting> settings;
    std::set<std::string> shown;
    const auto add = [&](const SettingControl &control)
    {
        const auto value = values.find(control.key);
        if (value != values.end() && shown.insert(control.key).second)
        {
            settings.push_back(EditorSetting::Of(control, value->second.text, changed.count(control.key) != 0));
        }
    };

    for (SettingControl control : offered)
    {
        control.key = LiveValues::Script + control.key;
        add(control);
    }
    for (const auto &[group, label] : {std::pair("pos", "Position"), {"rotation", "Rotation"}, {"scale", "Scale"}})
    {
        for (const char *axis : {"x", "y", "z"})
        {
            SettingControl control;
            control.kind = SettingControl::Kind::Number;
            control.key = std::string(LiveValues::Place) + group + "." + axis;
            control.label = std::string(label) + " " + static_cast<char>(axis[0] - 'a' + 'A');
            control.group = "Place";
            add(control);
        }
    }
    for (const auto &[key, value] : values)
    {
        SettingControl control;
        control.key = key;
        control.label = key.substr(key.find('.') + 1);
        control.group = "Script's values";
        if (value.kind == LiveValue::Kind::Number)
        {
            control.kind = SettingControl::Kind::Number;
        }
        else if (value.kind == LiveValue::Kind::Switch)
        {
            control.kind = SettingControl::Kind::Choice;
            control.options = {{"true", "On"}, {"false", "Off"}};
        }
        add(control);
    }
    return settings;
}
