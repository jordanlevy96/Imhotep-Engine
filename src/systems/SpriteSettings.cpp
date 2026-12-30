/** @file SpriteSettings.cpp Reads a Sprite component, and picks its frame. */

#include "systems/SpriteSettings.h"
#include "systems/SceneFields.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>

SpriteSettings SpriteSettings::Read(const YAML::Node &component)
{
    using SceneFields::Read;
    SceneFields::RequireMapOf(component, "Sprite", {"type", "picture", "columns", "rows", "frame", "frames", "fps", "loop",
                                                    "pixelsPerUnit", "pivotX", "pivotY", "facing", "shadow", "flip", "layer", "smooth"});
    SpriteSettings sprite;
    const YAML::Node picture = component["picture"];
    if (!picture || !picture.IsScalar() || picture.Scalar().empty())
    {
        throw YAML::Exception(component.Mark(), "Sprite requires a 'picture' field");
    }
    sprite.picture = picture.Scalar();
    if (const YAML::Node facing = component["facing"])
    {
        const std::string name = facing.IsScalar() ? facing.Scalar() : "";
        if (name != "camera" && name != "ground")
        {
            throw YAML::Exception(facing.Mark(), "'facing' must be camera or ground");
        }
        sprite.facing = name == "ground" ? SpriteFacing::Ground : SpriteFacing::Camera;
        sprite.pivot.y = name == "ground" ? 0.5f : 0.0f;
    }

    constexpr int most = 4096; ///< Frames across and down. Pictures larger than this fit on few graphics cards.
    Read(component["columns"], "columns", sprite.columns, 1, most);
    Read(component["rows"], "rows", sprite.rows, 1, most);
    const int all = sprite.columns * sprite.rows;
    Read(component["frame"], "frame", sprite.frame, 0, all - 1);
    Read(component["frames"], "frames", sprite.frames, 1, all - sprite.frame);
    Read(component["layer"], "layer", sprite.layer, -1000, 1000);
    Read(component["fps"], "fps", sprite.fps, 0.0f);
    Read(component["pixelsPerUnit"], "pixelsPerUnit", sprite.pixelsPerUnit, 0.001f);
    Read(component["pivotX"], "pivotX", sprite.pivot.x);
    Read(component["pivotY"], "pivotY", sprite.pivot.y);
    Read(component["shadow"], "shadow", sprite.shadow, 0.0f, 1.0f);
    Read(component["loop"], "loop", sprite.loop);
    Read(component["flip"], "flip", sprite.flip);
    Read(component["smooth"], "smooth", sprite.smooth);
    return sprite;
}

int SpriteSettings::FrameAt(double seconds) const
{
    if (frames <= 1)
    {
        return frame;
    }
    const auto played = static_cast<long long>(std::floor(std::max(seconds, 0.0) * fps + 1e-6)); // 0.5 s at 8 is 4, not 3.99
    return frame + static_cast<int>(loop ? played % frames : std::min<long long>(played, frames - 1));
}

bool SpriteSettings::IsOverAt(double seconds) const
{
    return !loop && frames > 1 && seconds * fps + 1e-6 >= frames;
}
