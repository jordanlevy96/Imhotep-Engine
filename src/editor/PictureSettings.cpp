/** @file PictureSettings.cpp Turns a Sprite component into the editor's controls, and back. */
#include "editor/PictureSettings.h"

#include "editor/SceneDocument.h"
#include "systems/SpriteSettings.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

namespace
{
    using Kind = SettingControl::Kind;
    using Options = std::vector<std::pair<std::string, std::string>>;

    std::string ToText(float value)
    {
        char text[32];
        std::snprintf(text, sizeof(text), "%.6g", value);
        return text;
    }

    std::string ToText(bool value) { return value ? "true" : "false"; }
}

bool PictureSettings::IsKey(const std::string &key)
{
    return key.rfind(Prefix, 0) == 0;
}

std::vector<EditorSetting> PictureSettings::Get(const YAML::Node &component)
{
    std::vector<EditorSetting> settings;
    if (!component)
    {
        return settings;
    }
    SpriteSettings sprite;
    try
    {
        sprite = SpriteSettings::Read(component);
    }
    catch (const YAML::Exception &)
    {
        return settings;
    }

    const auto add = [&](Kind kind, const char *group, const std::string &field, const char *label, const std::string &value,
                         const char *hint, double min, double max, int digits, const Options &options)
    {
        SettingControl control;
        control.kind = kind;
        control.group = group;
        control.key = Prefix + field;
        control.label = label;
        control.hint = hint;
        control.min = min;
        control.max = max;
        control.digits = digits;
        control.options = options;
        settings.push_back(EditorSetting::Of(control, value, static_cast<bool>(component[field]) && field != "picture"));
    };
    const auto slider = [&](const char *group, const char *field, const char *label, double value, double min, double max,
                            int digits, const char *hint)
    {
        // A slider needs two ends, also when there is only one frame to choose.
        add(Kind::Slider, group, field, label, ToText(static_cast<float>(value)), hint, min, std::max(max, min + 1.0), digits, {});
    };
    const auto choice = [&](const char *group, const char *field, const char *label, const std::string &value,
                            const Options &options, const char *hint)
    {
        add(Kind::Choice, group, field, label, value, hint, 0, 1, 0, options);
    };

    const int all = sprite.columns * sprite.rows;
    add(Kind::Text, "Picture", "picture", "File", sprite.picture, "In the resource folder. The Picture tab lists them.", 0, 1, 0, {});
    choice("Picture", "facing", "On the ground", sprite.facing == SpriteFacing::Ground ? "ground" : "camera",
           {{"camera", "Stands up"}, {"ground", "Lies flat"}}, "Flat ones turn with the object's rotation.");
    slider("Picture", "pixelsPerUnit", "Pixels per unit", sprite.pixelsPerUnit, 8, 256, 0,
           "Fewer make it larger. One value for the whole game keeps pictures in proportion.");
    slider("Picture", "layer", "Layer", sprite.layer, -5, 5, 0, "A higher one covers a lower one, wherever they are.");
    if (sprite.facing == SpriteFacing::Camera)
    {
        slider("Picture", "shadow", "Shadow", sprite.shadow, 0, 1, 2, "How dark. The sun in the Light tab says where it falls.");
    }
    choice("Picture", "flip", "Left and right", ToText(sprite.flip), {{"false", "As drawn"}, {"true", "Mirrored"}}, "");
    choice("Picture", "smooth", "Pixels", ToText(sprite.smooth), {{"true", "Smooth"}, {"false", "Sharp"}}, "Sharp is for pixel art.");
    slider("Frames", "columns", "Frames across", sprite.columns, 1, 16, 0, "How the file is cut.");
    slider("Frames", "rows", "Frames down", sprite.rows, 1, 16, 0, "");
    slider("Frames", "frame", "First frame", sprite.frame, 0, all - 1, 0, "They count from 0, row by row from the top.");
    slider("Frames", "frames", "Frames to play", sprite.frames, 1, all - sprite.frame, 0, "1 stands still.");
    slider("Frames", "fps", "Frames per second", sprite.fps, 0, 30, 1, "");
    choice("Frames", "loop", "At the end", ToText(sprite.loop), {{"true", "Start over"}, {"false", "Stop"}}, "");
    slider("Pivot", "pivotX", "Across", sprite.pivot.x, 0, 1, 2, "The spot of the picture that is at the object's position.");
    slider("Pivot", "pivotY", "Up", sprite.pivot.y, 0, 1, 2,
           "Put it where the picture touches the ground: that decides what covers what.");
    return settings;
}

YAML::Node PictureSettings::Change(const YAML::Node &component, const std::string &key, const std::optional<std::string> &value)
{
    const std::string field = key.substr(std::strlen(Prefix));
    YAML::Node fields(YAML::NodeType::Map);
    fields[field] = value ? YAML::Node(*value) : YAML::Node(YAML::NodeType::Null);

    const auto number = [&](const char *name, int fallback)
    {
        const bool changed = field == name;
        return changed ? (value ? std::atoi(value->c_str()) : fallback) : component[name].as<int>(fallback);
    };
    const int all = std::max(number("columns", 1), 1) * std::max(number("rows", 1), 1);
    const int frame = number("frame", 0);
    const int frames = number("frames", 1);
    if (field == "columns" || field == "rows" || field == "frame")
    {
        const int first = std::clamp(frame, 0, all - 1);
        if (first != frame)
        {
            fields["frame"] = first;
        }
        if (frames > all - first)
        {
            fields["frames"] = all - first;
        }
    }
    return fields;
}

std::vector<std::string> PictureSettings::ListFiles(const ResourceFolders &resources)
{
    namespace fs = std::filesystem;
    std::vector<std::string> files;
    const auto &kinds = SceneDocument::PictureExtensions();
    for (const std::string &folder : resources.GetFolders())
    {
        std::error_code error;
        for (fs::recursive_directory_iterator at(folder, fs::directory_options::skip_permission_denied, error), end;
             !error && at != end; at.increment(error))
        {
            if (at->is_regular_file(error) && std::find(kinds.begin(), kinds.end(), at->path().extension()) != kinds.end())
            {
                files.push_back(at->path().lexically_relative(folder).generic_string());
            }
        }
    }
    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end()); // The game's one stands in for the engine's.
    return files;
}
