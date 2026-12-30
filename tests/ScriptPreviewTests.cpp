/** @file ScriptPreviewTests.cpp Script and effect settings, and script previews, for the editor, with stand-ins for the renderers. */

#include "components/Lighting.h"
#include "controllers/Game.h"
#include "controllers/Registry.h"
#include "controllers/ScriptManager.h"
#include "editor/EffectSettings.h"
#include "editor/LightSettings.h"
#include "editor/PictureSettings.h"
#include "editor/ScriptPreview.h"
#include "support/LoggedTestMain.h"
#include "support/TestFiles.h"
#include "systems/SceneEnvironment.h"
#include "systems/ScriptFields.h"
#include "systems/SkySun.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <string>

namespace
{
    const std::string Resources = std::string(IMHOTEP_SOURCE_DIR) + "/res";

    struct PreviewFixture
    {
        TemporaryDirectory folder{"script-preview"};
        sol::state &lua = ScriptManager::GetInstance().GetLuaState();
        ScriptPreview preview;

        PreviewFixture()
        {
            lua["GameManager"] = lua.create_table_with("conf", lua.create_table_with("resPath", folder.Path().generic_string() + "/"));
            lua.script(R"(
                Calls = {}
                local function count(name) Calls[name] = (Calls[name] or 0) + 1 end
                Spawn = function() count("Spawn") end
                BackgroundTiles = { Configure = function(s) Ground = s count("Ground") end, Enable = function() end }
                BackgroundSky = { Configure = function(s) Sky = s count("Sky") end, Enable = function() end }
                SkySun = { SetOnScreen = function(x, y) Sun = { x, y } end, Clear = function() Sun = nil end }
                log_error = error
                log_warning = error
            )");
        }

        ~PreviewFixture() { preview.Clear(); }

        /// The engine's functions for objects, for previews that make some.
        void BindObjects()
        {
            lua["RegisterEntity"] = []() { return Registry::GetInstance().RegisterEntity(); };
            lua["DestroyEntity"] = [](EntityID id) { Registry::GetInstance().DestroyEntity(id); };
            lua["GetEntityByName"] = [](const std::string &name) { return Registry::GetInstance().GetEntityByName(name); };
            lua["RegisterLighting"] = [](EntityID id, EntityID light)
            {
                Lighting lighting(light);
                Registry::GetInstance().RegisterComponent<Lighting>(id, lighting);
            };
            lua["Place"] = [](EntityID id, float x) { Registry::GetInstance().GetComponent<Transform>(id).Pos.x = x; };
        }

        int Calls(const std::string &name) { return lua["Calls"][name].get_or(0); }

        /// A scene with one object whose script is the given Lua text.
        YAML::Node SceneWith(const std::string &script, const std::string &fields = "")
        {
            WriteFile(folder.Path() / "Thing.lua", script);
            return YAML::Load("scene: {objects: [{name: Thing, components: [{type: LuaScript, script: Thing.lua" +
                              (fields.empty() ? "" : ", " + fields) + "}]}]}");
        }

        void Show(const YAML::Node &scene, const ScriptPreview::Surroundings &surroundings = {})
        {
            preview.Show(scene, folder.Path().generic_string(), surroundings);
        }

        ScriptPreview::Setting Setting(const std::string &object, const std::string &key)
        {
            for (const auto &setting : preview.GetSettings(object))
            {
                if (setting.control.key == key)
                {
                    return setting;
                }
            }
            FAIL("no setting ", key);
            return {};
        }
    };
}

int main(int argc, char **argv)
{
    ScriptManager::GetInstance().GetLuaState().open_libraries(sol::lib::base, sol::lib::math, sol::lib::string,
                                                              sol::lib::table, sol::lib::io);
    return RunLoggedTests(argc, argv, "logs/script-preview-tests.log");
}

TEST_CASE_FIXTURE(PreviewFixture, "Scene fields keep the type the script gave them")
{
    sol::table script = lua.script("return { count = 3, size = 0.5, on = false, name = 'a', pos = { x = 1, y = 2 } }");
    ScriptFields::Apply(script, YAML::Load("{type: LuaScript, script: a.lua, count: 24, size: 2, on: true, name: 7, "
                                           "pos.y: 0.25, extra: 5, extra.y: 6}"));
    CHECK(script["count"].get_type() == sol::type::number);
    CHECK(script["count"].get<int>() == 24);
    CHECK(script["size"].get<double>() == 2.0);
    CHECK(script["on"].get_type() == sol::type::boolean);
    CHECK(script["on"].get<bool>());
    CHECK(script["name"].get<std::string>() == "7");
    CHECK(script["pos"]["y"].get<double>() == 0.25);
    CHECK(script["pos"]["x"].get<double>() == 1.0);
    // Nothing to go by: text, as before.
    CHECK(script["extra"].get_type() == sol::type::string);
    CHECK(script["extra.y"].get<std::string>() == "6");
    CHECK_FALSE(script["type"].valid());
    CHECK(script["__sceneFields"]["pos.y"].get<bool>());
    CHECK_FALSE(script["__sceneFields"]["pos.x"].get_or(false));

    // A number that isn't one stays what the scene says, so the script can complain about it.
    ScriptFields::Set(script, "count", "many");
    CHECK(script["count"].get<std::string>() == "many");
}

TEST_CASE_FIXTURE(PreviewFixture, "A controls list becomes sliders, choices, colors and text")
{
    const auto controls = SettingControl::ReadList(lua.script(R"(return { controls = {
        { key = "height", label = "Height", min = 10, max = 20, digits = 1, hint = "Up" },
        { key = "look", options = { "a", { value = 2, label = "Two" } }, group = "Looks" },
        { key = "tint", label = "Tint", color = true },
        { key = "name" },
        { label = "No key" },
        { key = "script", min = 0, max = 1 },
        { key = "backwards", min = 5, max = 1 },
    } })"));
    REQUIRE(controls.size() == 7);
    CHECK(controls[0].kind == SettingControl::Kind::Slider);
    CHECK(controls[0].group == "Settings");
    CHECK(controls[0].At(0.25) == "12.5");
    CHECK(controls[0].At(-3.0) == "10.0");
    CHECK(controls[0].At(3.0) == "20.0");
    CHECK(controls[0].Across(12.5) == 0.25);
    CHECK(controls[0].Across(99.0) == 1.0);
    CHECK(controls[1].kind == SettingControl::Kind::Choice);
    CHECK(controls[1].options == std::vector<std::pair<std::string, std::string>>{{"a", "a"}, {"2", "Two"}});
    CHECK(controls[2].key == "tint.r");
    CHECK(controls[4].key == "tint.b");
    CHECK(controls[4].channel == "b");
    CHECK(controls[5].kind == SettingControl::Kind::Text);
    CHECK(controls[5].label == "name");
    CHECK(controls[6].kind == SettingControl::Kind::Text);
}

TEST_CASE_FIXTURE(PreviewFixture, "Typed values are checked")
{
    std::string error;
    SettingControl slider;
    slider.kind = SettingControl::Kind::Slider;
    slider.label = "Height";
    slider.digits = 0;
    CHECK(slider.FromTyping(" 240 ", "", error) == "240");
    CHECK(slider.FromTyping("700.4", "", error) == "700"); // Past the slider's end is allowed.
    CHECK(slider.FromTyping("-0.2", "", error) == "0");
    for (const std::string wrong : {"", "tall", "12x", "nan", "inf", "1e300"})
    {
        CAPTURE(wrong);
        error.clear();
        CHECK_FALSE(slider.FromTyping(wrong, "", error));
        CHECK(error == "Height needs a number.");
    }

    SettingControl files;
    files.label = "Shapes";
    files.files = "models/*.obj";
    CHECK(files.FromTyping("cube.obj , pyramid.obj", Resources, error) == "cube.obj,pyramid.obj");
    for (const std::string wrong : {"", "cube.obj,", "missing.obj", "../shaders/Basic.shader"})
    {
        CAPTURE(wrong);
        CHECK_FALSE(files.FromTyping(wrong, Resources, error));
    }
}

TEST_CASE_FIXTURE(PreviewFixture, "Only a script that asks for it runs in the editor, and its globals stay its own")
{
    lua["Thing"] = "the page's own";
    const std::string body = "Thing = { controls = { { key = 'size', min = 0, max = 10 } }, size = 4, "
                             "ready = function(self) Spawn() Leaked = self.size end";

    Show(SceneWith(body + " }"));
    CHECK(preview.GetSettings("Thing").size() == 1);
    CHECK(Calls("Spawn") == 0);

    auto scene = SceneWith(body + ", editorPreview = true }");
    preview.Clear();
    Show(scene);
    CHECK(Calls("Spawn") == 1);
    Show(scene);
    CHECK_MESSAGE(Calls("Spawn") == 1, "an unchanged object ran again");
    Show(SceneWith(body + ", editorPreview = true }", "size: 7"));
    CHECK(Calls("Spawn") == 2);
    CHECK(Setting("Thing", "size").value == "7.00");
    CHECK(Setting("Thing", "size").across == doctest::Approx(0.7));
    CHECK(Setting("Thing", "size").authored);

    CHECK(lua["Thing"].get<std::string>() == "the page's own");
    CHECK_FALSE(lua["Leaked"].valid());
}

TEST_CASE_FIXTURE(PreviewFixture, "A script that can't load or run alone does no harm")
{
    Show(SceneWith("Spawn() Thing = { controls = { { key = 'size' } } }"));
    CHECK(preview.GetSettings("Thing").empty());
    CHECK(Calls("Spawn") == 0);
    Show(SceneWith("this is not Lua"));
    CHECK(preview.GetSettings("Thing").empty());

    preview.Clear();
    Show(SceneWith("Thing = { editorPreview = true, controls = { { key = 'size' } }, ready = function() error('broken') end }"));
    CHECK(preview.GetError("Thing") == doctest::Contains("broken"));
    CHECK(preview.GetSettings("Thing").size() == 1);
}

TEST_CASE_FIXTURE(PreviewFixture, "The scene's own terrain settings win over the look it names")
{
    const auto scene = [](const std::string &fields)
    {
        return YAML::Load("scene: {objects: [{name: TiledBackground, components: [{type: LuaScript, "
                          "script: scripts/backgrounds/TiledBackground.lua" + fields + "}]}]}");
    };
    preview.Show(scene(""), Resources, {});
    CHECK(lua["Ground"]["mountainHeight"].get<double>() == 240.0);
    CHECK(Setting("TiledBackground", "terrain").value == "folds");

    preview.Show(scene(", terrain: peaks"), Resources, {});
    CHECK(lua["Ground"]["mountainHeight"].get<double>() == 200.0);
    CHECK(Setting("TiledBackground", "mountainHeight").value == "200");
    CHECK_FALSE(Setting("TiledBackground", "mountainHeight").authored);

    preview.Show(scene(", terrain: peaks, mountainHeight: 320"), Resources, {});
    CHECK(lua["Ground"]["mountainHeight"].get<double>() == 320.0);
    CHECK(lua["Ground"]["mountainSource"].get<std::string>() == "peaks");
}

TEST_CASE_FIXTURE(PreviewFixture, "Every setting VaporQube's scripts offer exists, and its slider reaches today's value")
{
    preview.Show(YAML::LoadFile(Resources + "/games/vaporqube/scenes/Scene.yaml"), Resources, {});
    CHECK(Calls("Sky") == 1);
    CHECK(Calls("Ground") == 1);
    for (const std::string object : {"SkyBackground", "TiledBackground", "FlyingProps"})
    {
        const auto settings = preview.GetSettings(object);
        CHECK(settings.size() >= 14);
        std::map<std::string, int> keys;
        for (const auto &[control, value, across, authored] : settings)
        {
            CAPTURE(object);
            CAPTURE(control.key);
            CHECK(++keys[control.key] == 1);
            REQUIRE_FALSE(value.empty());
            if (control.kind == SettingControl::Kind::Slider)
            {
                const double number = std::stod(value);
                CHECK(number >= control.min);
                CHECK(number <= control.max);
            }
            if (control.kind == SettingControl::Kind::Choice)
            {
                CHECK(std::any_of(control.options.begin(), control.options.end(),
                                  [&](const auto &option) { return option.first == value; }));
            }
        }
    }
    CHECK(preview.GetSettings("light").empty());
    CHECK(preview.GetSettings("GameGrid").empty());
}

TEST_CASE_FIXTURE(PreviewFixture, "Marked uniforms of an effect become the same controls that scripts list")
{
    const auto effects = folder.Path() / "shaders/effects";
    std::filesystem::create_directories(effects);
    WriteFile(effects / "Test.shader",
              "uniform sampler2D picture;\n"
              "uniform float hidden = 1.0; // a note, not a setting\n"
              "uniform float amount = .5; // { label = \"Amount\", min = 0, max = 2, hint = \"More; or less\", group = \"A\" }\n"
              "  uniform int   count=3;// { label = \"Count\", min = 0, max = 10 }\n"
              "uniform bool on = true; // { label = \"On\" }\n"
              "uniform vec3 tint = vec3(1, 0.5, 0.25); // { label = \"Tint\", color = true }\n"
              "uniform int look = 1; // { options = { { value = 1, label = \"One\" }, { value = 2, label = \"Two\" } } }\n");
    const std::string resources = folder.Path().generic_string();
    CHECK(EffectSettings::ListEffects(resources) == std::vector<std::string>{"Test"});
    CHECK(EffectSettings::Describe(resources, "Test").empty());

    EffectSettings reader;
    const auto settings = reader.Get({"Test", true, {{"amount", 1.5f}, {"tint.g", 1.0f}}}, resources);
    CHECK(reader.GetError({"Test", true, {}}, resources) == "");
    REQUIRE(settings.size() == 7);
    CHECK(settings[0].control.label == "Amount");
    CHECK(settings[0].control.hint == "More; or less");
    CHECK(settings[0].value == "1.50");
    CHECK(settings[0].across == doctest::Approx(0.75));
    CHECK(settings[0].authored);
    CHECK(settings[1].value == "3");
    CHECK_FALSE(settings[1].authored);
    CHECK(settings[2].control.kind == SettingControl::Kind::Choice);
    CHECK(settings[2].value == "1");
    CHECK(settings[3].control.key == "tint.r");
    CHECK(settings[4].value == "1.00");
    CHECK(settings[5].value == "0.25");
    CHECK(settings[6].control.options.size() == 2);
}

TEST_CASE_FIXTURE(PreviewFixture, "Mistakes in an effect's file or settings are named")
{
    const auto effects = folder.Path() / "shaders/effects";
    std::filesystem::create_directories(effects);
    const std::string resources = folder.Path().generic_string();
    EffectSettings reader;
    const auto errorOf = [&](const std::string &line)
    {
        WriteFile(effects / "Test.shader", "\n" + line + "\n");
        reader.Clear();
        return reader.GetError({"Test", true, {}}, resources);
    };
    CHECK(reader.GetError({"Gone", true, {}}, resources) == doctest::Contains("There is no effect 'Gone'"));
    CHECK(reader.Get({"Gone", true, {}}, resources).empty());
    for (const std::string wrong : {"uniform vec2 size = vec2(1.0); // { min = 0 }", "uniform float size; // { min = 0 }",
                                    "uniform float size = OTHER * 2.0; // { min = 0 }", "uniform vec3 size = vec3(1.0, 2.0); // { }"})
    {
        CAPTURE(wrong);
        CHECK(errorOf(wrong) == doctest::Contains("Test.shader line 2: write a setting as"));
    }
    CHECK(errorOf("uniform float size = 1.0; // { min = }") ==
          "Test.shader line 2: the braces behind 'size' are not a Lua table");
    CHECK(errorOf("uniform float size = 1.0; // { min = 0, max = 2 }") == "");
    CHECK(reader.GetError({"Test", true, {{"sizes", 1.0f}, {"zoom", 1.0f}}}, resources) ==
          "'Test' has no setting 'sizes', only size. 'Test' has no setting 'zoom', only size.");
}

TEST_CASE_FIXTURE(PreviewFixture, "Every effect in the engine's resources has settings, and their sliders reach the start values")
{
    EffectSettings reader;
    const auto names = EffectSettings::ListEffects(Resources);
    CHECK(names.size() >= 7);
    for (const std::string &name : names)
    {
        CAPTURE(name);
        CHECK(reader.GetError({name, true, {}}, Resources) == "");
        const auto settings = reader.Get({name, true, {}}, Resources);
        CHECK_FALSE(settings.empty());
        CHECK_MESSAGE(!EffectSettings::Describe(Resources, name).empty(), "the file must start with '// ", name, ": what it does'");
        for (const auto &setting : settings)
        {
            CAPTURE(setting.control.key);
            if (setting.control.kind == SettingControl::Kind::Choice)
            {
                continue;
            }
            const double number = std::stod(setting.value);
            CHECK(number >= setting.control.min);
            CHECK(number <= setting.control.max);
        }
    }
}

namespace
{
    struct LightFixture
    {
        YAML::Node scene;
        bool sky = false;

        LightFixture() { Load("{}"); }

        void Load(const std::string &yaml) { scene.reset(YAML::Load(yaml)); }

        /// The shown setting, or one without a key.
        EditorSetting Get(const std::string &key) const
        {
            for (const auto &setting : LightSettings::Get(scene, sky))
            {
                if (setting.control.key == key)
                {
                    return setting;
                }
            }
            return {};
        }

        bool Has(const std::string &key) const { return !Get(key).control.key.empty(); }
    };
}

TEST_CASE_FIXTURE(LightFixture, "The light's settings show what the scene has, or its defaults")
{
    CHECK_MESSAGE(Get("sun.intensity").value == "0.00", "a scene without a sun has none");
    CHECK_FALSE(Get("sun.intensity").authored);
    CHECK(Get("exposure").value == "1.00");

    Load("environment: { sun: { direction: { x: 0, y: -1, z: -1 }, color: { g: 0.5 } }, exposure: 0.65 }");
    CHECK(Get("sun.intensity").value == "1.00");
    CHECK(Get("sun.height").value == "45");
    CHECK(std::abs(std::stoi(Get("sun.around").value)) == 180);
    CHECK(Get("sun.height").authored);
    CHECK(Get("sun.around").authored);
    CHECK(Get("sun.color.g").value == "0.50");
    CHECK(Get("sun.color.g").authored);
    CHECK_FALSE(Get("sun.color.r").authored);
    CHECK(Get("exposure").authored);
    CHECK_FALSE(Get("ambient.sky.r").authored);
}

TEST_CASE_FIXTURE(LightFixture, "Height and around change one angle of the direction and keep the other")
{
    Load("environment: { sun: { direction: { x: -1, y: -1, z: 0 } } }"); // From the right, 45 degrees up
    REQUIRE(Get("sun.around").value == "90");
    const auto apply = [&](const std::string &key, const std::string &value)
    {
        for (const auto &[path, text] : LightSettings::Change(scene, key, value))
        {
            scene["environment"]["sun"]["direction"][path.substr(path.rfind('.') + 1)] = *text;
        }
    };
    apply("sun.height", "90");
    CHECK(Get("sun.height").value == "90");
    apply("sun.height", "10");
    CHECK_MESSAGE(Get("sun.around").value == "90", "going over the top must not turn the light");
    apply("sun.around", "-30");
    CHECK(Get("sun.around").value == "-30");
    CHECK(Get("sun.height").value == "10");

    const auto reset = LightSettings::Change(scene, "sun.height", std::nullopt);
    REQUIRE(reset.size() == 1);
    CHECK(reset.count("sun.direction") == 1);
}

TEST_CASE_FIXTURE(LightFixture, "A light that follows the sky has no direction of its own to set, unless the sky has no sun")
{
    Load("environment: { sun: { followSky: true, raise: 12.5 } }");
    CHECK(Get("sun.followSky").value == "true");
    CHECK(Has("sun.height"));
    CHECK_FALSE(Has("sun.raise"));
    CHECK(Get("sun.followSky").control.hint == doctest::Contains("Nothing in this scene draws a sun"));
    sky = true;
    CHECK_FALSE(Has("sun.height"));
    CHECK_FALSE(Has("sun.around"));
    CHECK(Get("sun.raise").value == "12.5");

    CHECK_MESSAGE(!LightSettings::Change(scene, "sun.followSky", "false").at("sun.followSky"), "off is no field at all");
    CHECK(LightSettings::Change(scene, "sun.followSky", "true").at("sun.followSky") == "true");
}

TEST_CASE_FIXTURE(PreviewFixture, "The sky says where its sun is, and that it has none")
{
    const auto sky = [&](const std::string &fields)
    {
        preview.Show(YAML::Load("scene: {objects: [{name: SkyBackground, components: [{type: LuaScript, "
                                "script: scripts/backgrounds/SkyBackground.lua" + fields + "}]}]}"), Resources, {});
    };
    sky(", sunPos.x: 0.25");
    REQUIRE(lua["Sun"].get_type() == sol::type::table);
    CHECK(lua["Sun"][1].get<double>() == 0.25);
    CHECK(lua["Sun"][2].get<double>() == 0.6);
    sky(", sunRadius: 0");
    CHECK_FALSE(lua["Sun"].valid());
}

TEST_CASE_FIXTURE(PreviewFixture, "A preview can make objects, which are its own and go with it")
{
    BindObjects();
    Registry &registry = Registry::GetInstance();
    const EntityID thing = registry.RegisterEntity("Thing");
    const std::string script = R"(Thing = {
        count = 3,
        ready = function() error('the preview replaces ready') end,
        editorPreview = function(self)
            Parent = self.__entityId
            for i = 1, self.count do Place(RegisterEntity(), math.random()) end
        end })";
    const auto places = [&]()
    {
        std::vector<float> list;
        for (const EntityID id : preview.GetCreated("Thing"))
        {
            list.push_back(registry.GetComponent<Transform>(id).Pos.x);
        }
        return list;
    };
    const auto before = registry.GetEntityCount();
    const YAML::Node scene = SceneWith(script);
    const std::string saved = YAML::Dump(scene);

    Show(scene, {{{"Thing", thing}}, {}});
    REQUIRE_MESSAGE(preview.GetError("Thing").empty(), preview.GetError("Thing"));
    CHECK(registry.GetEntityCount() == before + 3);
    CHECK(preview.GetOwner(preview.GetCreated("Thing").back()) == "Thing");
    CHECK(preview.GetOwner(thing).empty());
    CHECK_MESSAGE(YAML::Dump(scene) == saved, "the scene must not learn about them");
    const auto first = places();
    CHECK(first[0] != first[1]);

    // Another setting shows other objects in place of these. What is random stays, so only the change shows.
    Show(SceneWith(script, "count: 5"), {{{"Thing", thing}}, {}});
    CHECK(registry.GetEntityCount() == before + 5);
    auto more = places();
    more.resize(3);
    CHECK(more == first);

    // Nothing changed: the same objects stay.
    const auto kept = preview.GetCreated("Thing");
    Show(SceneWith(script, "count: 5"), {{{"Thing", thing}}, {}});
    CHECK(preview.GetCreated("Thing") == kept);

    // The scene's object was made again, as after an undo. What hung on the old one is gone, so the preview runs again.
    Show(SceneWith(script, "count: 5"), {{{"Thing", registry.RegisterEntity("Thing")}}, {}});
    CHECK(preview.GetCreated("Thing") != kept);
    CHECK(registry.GetEntityCount() == before + 6);

    Show(YAML::Load("scene: {objects: []}"));
    CHECK(registry.GetEntityCount() == before + 1);
}

TEST_CASE_FIXTURE(PreviewFixture, "A preview can't reach the editor's page, camera or the scene's own objects")
{
    BindObjects();
    lua["SetUIValue"] = [&]() { FAIL("the page belongs to the editor"); };
    lua["RefreshUI"] = [&]() { FAIL("the page belongs to the editor"); };
    lua["MoveCamera"] = []() { Game::GetInstance().cam->transform.Pos.x += 5.0f; };
    lua["CameraX"] = []() { return Game::GetInstance().cam->transform.Pos.x; };
    Registry &registry = Registry::GetInstance();
    const EntityID thing = registry.RegisterEntity("Thing");
    Camera *before = Game::GetInstance().cam;

    ScriptPreview::Surroundings surroundings{{{"Thing", thing}}, glm::vec3(9.0f, 0.0f, 0.0f)};
    Show(SceneWith(R"(Thing = { editorPreview = function(self)
        SetUIValue("data.score", 1)
        RefreshUI()
        DestroyEntity(GetEntityByName("Thing"))
        DestroyEntity(RegisterEntity())
        Seen = CameraX()
        assert(Seen == 9)
        MoveCamera()
        assert(CameraX() == 14)
        RegisterEntity()
    end })"), surroundings);
    CHECK_MESSAGE(preview.GetError("Thing").empty(), preview.GetError("Thing"));
    CHECK(registry.IsEntityAlive(thing));
    CHECK(preview.GetCreated("Thing").size() == 1);
    CHECK(Game::GetInstance().cam == before);
}

TEST_CASE_FIXTURE(PreviewFixture, "A preview that fails leaves nothing half done, and says why")
{
    BindObjects();
    const auto before = Registry::GetInstance().GetEntityCount();
    Show(SceneWith("Thing = { editorPreview = function() RegisterEntity() RegisterEntity() error('no board') end }"));
    CHECK(preview.GetError("Thing") == doctest::Contains("no board"));
    CHECK(preview.GetCreated("Thing").empty());
    CHECK(Registry::GetInstance().GetEntityCount() == before);

    preview.Clear(); // As opening the scene again does. Only then are the scripts' files read again.
    // Drawing an object whose lamp doesn't exist would end the editor.
    Show(SceneWith("Thing = { editorPreview = function() RegisterLighting(RegisterEntity(), GetEntityByName('lamp')) end }"));
    CHECK(preview.GetError("Thing") == doctest::Contains("needs an object for its light"));
    CHECK(Registry::GetInstance().GetEntityCount() == before);

    preview.Clear();
    Show(SceneWith("Thing = { editorPreview = function() RegisterEntity() end }"));
    CHECK(preview.GetError("Thing").empty());
    CHECK(Registry::GetInstance().GetEntityCount() == before + 1);
}

TEST_CASE_FIXTURE(PreviewFixture, "A script that requires the scene's modules gets them, set up as in the game")
{
    BindObjects();
    WriteFile(folder.Path() / "Rules.lua", R"(local Rules = { _contract = { role = "game", requires = { "constants" } } }
        function Rules:init(ctx) self.width = ctx.constants.width * 2 ctx.ui.setValue("a", 1) end
        return Rules)");
    WriteFile(folder.Path() / "Numbers.lua", R"(local Numbers = { _contract = { role = "constants" } }
        function Numbers:init() self.width = 2 end
        return Numbers)");
    YAML::Node scene = SceneWith(R"(Thing = { _contract = { requires = { "game" } },
        controls = { { key = "speed", min = 0, max = 1 } }, speed = 1,
        editorPreview = function() for i = 1, SceneModules.game.width do RegisterEntity() end end })");
    scene["scripts"] = YAML::Load("[Rules.lua, Numbers.lua]");
    Show(scene);
    CHECK_MESSAGE(preview.GetError("Thing").empty(), preview.GetError("Thing"));
    CHECK(preview.GetCreated("Thing").size() == 4);
    CHECK(preview.GetSettings("Thing").size() == 1);
    CHECK_FALSE(lua["SceneModules"].valid());
    CHECK_FALSE(lua["Rules"].valid());

    scene["scripts"] = YAML::Load("[Numbers.lua]");
    Show(scene);
    CHECK_MESSAGE(preview.GetError("Thing") == doctest::Contains("game"), "a missing module must be named");
    scene["scripts"] = YAML::Load("[Missing.lua]");
    Show(scene);
    CHECK(preview.GetError("Thing") == doctest::Contains("Missing.lua"));
}

TEST_CASE("A picture's component becomes controls, and a changed control becomes fields of it")
{
    const auto component = YAML::Load("{ type: Sprite, picture: walk.png, columns: 4, rows: 3, frame: 8, frames: 4, facing: ground }");
    const auto settings = PictureSettings::Get(component);
    const auto find = [&](const std::string &key)
    {
        const auto at = std::find_if(settings.begin(), settings.end(), [&](const auto &one) { return one.control.key == key; });
        REQUIRE(at != settings.end());
        return *at;
    };
    CHECK(find("picture/picture").value == "walk.png");
    CHECK(find("picture/facing").value == "ground");
    CHECK(find("picture/frame").value == "8");
    CHECK_MESSAGE(find("picture/frame").control.max == 11, "4 by 3 frames count from 0 to 11");
    CHECK(find("picture/columns").authored);
    CHECK_FALSE(find("picture/fps").authored);
    CHECK(PictureSettings::Get(YAML::Node()).empty());
    CHECK_MESSAGE(PictureSettings::Get(YAML::Load("{ type: Sprite }")).empty(), "a broken component must not stop the editor");

    CHECK(PictureSettings::IsKey("picture/fps"));
    CHECK_FALSE(PictureSettings::IsKey("fps"));
    const auto faster = PictureSettings::Change(component, "picture/fps", "12");
    CHECK(faster.size() == 1);
    CHECK(faster["fps"].as<std::string>() == "12");
    CHECK_MESSAGE(PictureSettings::Change(component, "picture/fps", std::nullopt)["fps"].IsNull(), "going back takes the field out");

    // With one row left, frames 8 to 11 are gone.
    const auto oneRow = PictureSettings::Change(component, "picture/rows", "1");
    CHECK(oneRow["frame"].as<int>() == 3);
    CHECK(oneRow["frames"].as<int>() == 1);
}

TEST_CASE("Every picture in the resource folder is offered, and nothing else")
{
    TemporaryDirectory folder("picture-files");
    std::filesystem::create_directories(folder.Path() / "art" / "people");
    for (const char *file : {"b.png", "a.txt", "art/people/walk.png", "art/wall.jpg"})
    {
        WriteFile(folder.Path() / file, "");
    }
    CHECK(PictureSettings::ListFiles(folder.Path().string()) ==
          std::vector<std::string>{"art/people/walk.png", "art/wall.jpg", "b.png"});
    CHECK(PictureSettings::ListFiles((folder.Path() / "missing").string()).empty());

    // A game's own beside the engine's. The one that both have is there once.
    std::filesystem::create_directories(folder.Path() / "game");
    WriteFile(folder.Path() / "game" / "wall.jpg", "");
    WriteFile(folder.Path() / "game" / "own.png", "");
    CHECK(PictureSettings::ListFiles({(folder.Path() / "game").string(), (folder.Path() / "art").string()}) ==
          std::vector<std::string>{"own.png", "people/walk.png", "wall.jpg"});
}
