/** @file LiveValuesTests.cpp What the editor shows and changes of an object in a running game, without the two processes. */

#include "controllers/Registry.h"
#include "controllers/ScriptManager.h"
#include "editor/LiveSettings.h"
#include "support/LoggedTestMain.h"
#include "systems/LiveValues.h"
#include "systems/SceneTransform.h"

#include <filesystem>

int main(int argc, char **argv)
{
    ScriptManager::GetInstance().GetLuaState().open_libraries(sol::lib::base, sol::lib::math, sol::lib::string, sol::lib::table);
    return RunLoggedTests(argc, argv, (std::filesystem::temp_directory_path() / "imhotep-live-values.log").string());
}

namespace
{
    struct Running
    {
        Registry &registry = Registry::GetInstance();
        sol::state &lua = ScriptManager::GetInstance().GetLuaState();
        EntityID thing = registry.RegisterEntity("Thing");
        sol::table script;

        ~Running()
        {
            if (registry.IsEntityAlive(thing))
            {
                registry.DestroyEntity(thing);
            }
        }

        void Attach(const std::string &table)
        {
            script = lua.script("return " + table);
            Registry::AttachScript(thing, "Thing", script);
        }

        std::string Get(const std::string &key)
        {
            const auto values = LiveValues::Read("Thing");
            REQUIRE(values);
            const auto found = values->find(key);
            return found == values->end() ? "(none)" : found->second.text;
        }
        bool Set(const std::string &key, const std::string &text) { return LiveValues::Set("Thing", key, text); }
        Transform &Place() { return registry.GetComponent<Transform>(thing); }
    };
}

TEST_CASE_FIXTURE(Running, "An object's place is read and set, one number at a time")
{
    Place().Pos = glm::vec3(1.0f, 0.1f, -2.00004f);
    CHECK(Get("transform.pos.x") == "1");
    CHECK(Get("transform.pos.y") == "0.1");
    CHECK(Get("transform.pos.z") == "-2");
    CHECK(Get("transform.scale.x") == "1");
    CHECK(Set("transform.pos.y", "2.5"));
    CHECK(Set("transform.scale.z", "3"));
    CHECK(Place().Pos.y == 2.5f);
    CHECK(Place().Pos.z == -2.00004f);
    CHECK(Place().Scale == glm::vec3(1.0f, 1.0f, 3.0f));

    CHECK(Set("transform.rotation.y", "135"));
    CHECK(Set("transform.rotation.x", "30"));
    CHECK(Get("transform.rotation.y") == "135");
    CHECK(Get("transform.rotation.x") == "30");
    CHECK(std::abs(glm::dot(Place().Rotation, SceneTransform::FromDegrees({30.0f, 135.0f, 0.0f}))) == doctest::Approx(1.0f));

    CHECK_FALSE(Set("transform.pos.y", "up"));
    CHECK_FALSE(Set("transform.pos.y", ""));
    CHECK_FALSE(Set("transform.pos.y", "nan"));
    CHECK_FALSE(Set("transform.pos.w", "1"));
    CHECK(Place().Pos.y == 2.5f);
    CHECK_FALSE(LiveValues::Read("Nobody"));
    CHECK_FALSE(LiveValues::Set("Nobody", "transform.pos.y", "1"));
}

TEST_CASE("A rotation comes back as the same one, and a turn around Y alone stays one")
{
    for (float x = -180.0f; x <= 180.0f; x += 30.0f)
    {
        for (float y = -180.0f; y <= 180.0f; y += 30.0f)
        {
            for (float z = -180.0f; z <= 180.0f; z += 45.0f)
            {
                CAPTURE(x);
                CAPTURE(y);
                CAPTURE(z);
                const glm::quat rotation = SceneTransform::FromDegrees({x, y, z});
                const glm::quat back = SceneTransform::FromDegrees(SceneTransform::ToDegrees(rotation));
                CHECK(std::abs(glm::dot(rotation, back)) == doctest::Approx(1.0f).epsilon(0.0001));
            }
        }
    }
    for (float y = -175.0f; y < 180.0f; y += 5.0f)
    {
        const glm::vec3 degrees = SceneTransform::ToDegrees(SceneTransform::FromDegrees({0.0f, y, 0.0f}));
        CHECK(degrees.x == doctest::Approx(0.0f));
        CHECK(degrees.y == doctest::Approx(y).epsilon(0.001));
        CHECK(degrees.z == doctest::Approx(0.0f));
    }
}

TEST_CASE_FIXTURE(Running, "A script's fields are read with their kinds, and set without losing them")
{
    Attach("{ controls = { { key = 'speed' } }, speed = 3, name = 'a=b', on = true, sun = { x = 0.5, deep = { no = 1 } },"
           " _own = 1, __entityId = 7, ready = function() end, [1] = 'no' }");
    const auto values = LiveValues::Read("Thing");
    REQUIRE(values);
    std::string names;
    for (const auto &[key, value] : *values)
    {
        names += key.rfind(LiveValues::Script, 0) == 0 ? key + " " : "";
    }
    CHECK(names == "script.name script.on script.speed script.sun.x ");
    CHECK(values->at("script.speed") == LiveValue{"3", LiveValue::Kind::Number});
    CHECK(values->at("script.name") == LiveValue{"a=b", LiveValue::Kind::Text});
    CHECK(values->at("script.on") == LiveValue{"true", LiveValue::Kind::Switch});

    CHECK(Set("script.speed", "4.5"));
    CHECK(Set("script.sun.x", "1"));
    CHECK(Set("script.on", "false"));
    CHECK(Set("script.name", ""));
    CHECK(script["speed"].get<double>() == 4.5);
    CHECK(script["sun"]["x"].get<double>() == 1.0);
    CHECK_FALSE(script["on"].get<bool>());
    CHECK(script["name"].get<std::string>() == "");
    CHECK_MESSAGE(script["__sceneFields"]["speed"].get_or(false), "as if the scene had set it");

    // A script that gets text where it counts would stop.
    CHECK_FALSE(Set("script.speed", "fast"));
    CHECK_FALSE(Set("script.on", "maybe"));
    CHECK_FALSE(Set("script.new", "1"));
    CHECK_FALSE(Set("script._own", "2"));
    CHECK(script["speed"].get<double>() == 4.5);
}

TEST_CASE_FIXTURE(Running, "A script that only shows its settings shows them again")
{
    Attach("{ editorPreview = true, size = 1, shown = 0, ready = function(self) self.shown = self.size end }");
    CHECK(Set("script.size", "5"));
    CHECK(Get("script.shown") == "5");

    // Anything else in ready() must not happen twice. It ran when the script was attached.
    Attach("{ editorPreview = function() end, size = 1, shown = 0, ready = function(self) self.shown = self.size end }");
    CHECK(Set("script.size", "5"));
    CHECK(Get("script.shown") == "1");
}

TEST_CASE_FIXTURE(Running, "The values that a script works out count, not the fields they come from")
{
    Attach("{ ready = function() end, look = 'flat', height = 1, settings = function(self)"
           " return { look = self.look, height = self.look == 'peaks' and 9 or self.height, wide = 2 } end }");
    CHECK(Get("script.height") == "1");
    CHECK(Get("script.wide") == "2");
    CHECK(Set("script.look", "peaks"));
    CHECK(Get("script.height") == "9");
}

TEST_CASE_FIXTURE(Running, "The editor shows a script's settings first, then the place, then the rest")
{
    Attach("{ ready = function() end, speed = 2, tint = { r = 1, g = 0.5, b = 0 }, score = 10, over = false }");
    const sol::table offered = lua.script("return { controls = { { key = 'speed', label = 'Speed', min = 0, max = 4 },"
                                          " { key = 'tint', label = 'Tint', color = true }, { key = 'gone', label = 'Gone' } } }");
    const auto settings = LiveSettings::Get(*LiveValues::Read("Thing"), SettingControl::ReadList(offered), {{"script.score", "0"}});
    std::string keys;
    for (const auto &setting : settings)
    {
        keys += setting.control.key + (setting.authored ? "* " : " ");
    }
    CHECK(keys == "script.speed script.tint.r script.tint.g script.tint.b "
                  "transform.pos.x transform.pos.y transform.pos.z transform.rotation.x transform.rotation.y transform.rotation.z "
                  "transform.scale.x transform.scale.y transform.scale.z script.over script.score* ");
    CHECK(settings[0].control.kind == SettingControl::Kind::Slider);
    CHECK(settings[0].across == 0.5);
    CHECK(settings[4].control.label == "Position X");

    std::string error;
    const SettingControl &score = settings.back().control;
    CHECK(score.FromTyping(" 1.25 ", {}, error) == std::optional<std::string>("1.25"));
    CHECK_FALSE(score.FromTyping("many", {}, error));
    CHECK(error == "score needs a number.");
    CHECK(settings[13].control.kind == SettingControl::Kind::Choice);
}
