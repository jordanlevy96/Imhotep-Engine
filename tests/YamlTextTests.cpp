/** @file YamlTextTests.cpp Saving edits into YAML text without losing its comments and layout. */
#include "util/YamlText.h"

#include <doctest/doctest.h>

#include <functional>
#include <string>
#include <utility>

namespace
{
    const std::string scene =
        "# What this scene is for\n"
        "name: \"Yard\"\n"
        "\n"
        "# Loaded in order\n"
        "scripts:\n"
        "  - \"a.lua\"\n"
        "  - \"b.lua\"   # needs a\n"
        "\n"
        "scene:\n"
        "  objects:\n"
        "    # The one light\n"
        "    - name: \"lamp\"\n"
        "      transform:\n"
        "        pos: { x: 1.0, y: 2.0, z: 3.0 }   # above the door\n"
        "      components:\n"
        "        - type: \"RenderComponent\"\n"
        "          shader: \"Basic.shader\"   # unlit\n"
        "          model: \"cube.obj\"\n"
        "\n"
        "    # ---- Things to pick up ----\n"
        "\n"
        "    # Heavy\n"
        "    - name: \"crate\"\n"
        "      # Not tuned yet\n"
        "      mass: 40.0\n"
        "      model: \"cube.obj\"\n"
        "\n"
        "    - name: \"coin\"\n"
        "      mass: 0.1\n"
        "    # - name: \"key\"\n"
        "\n"
        "# Engine parts it needs\n"
        "capabilities:\n"
        "  ui: true\n";

    /// Saves text after edit has changed its data.
    std::string Saved(const std::string &text, const std::function<void(YAML::Node)> &edit)
    {
        YAML::Node data = YAML::Clone(YAML::Load(text));
        edit(data);
        const auto result = YamlText::Update(text, data);
        REQUIRE_MESSAGE(result.has_value(), "the text could not be updated");
        CHECK_MESSAGE(YamlText::SameData(YAML::Load(*result), data), "saved data differs from the edited data");
        return *result;
    }

    /// scene with one part replaced.
    std::string SceneWith(const std::string &before, const std::string &after)
    {
        std::string text = scene;
        const auto place = text.find(before);
        REQUIRE_MESSAGE(place != std::string::npos, "test text not found: " << before);
        return text.replace(place, before.size(), after);
    }

    /// The same list in another order; -1 stands for extra.
    YAML::Node Reordered(const YAML::Node &list, std::initializer_list<int> order, const YAML::Node &extra = {})
    {
        YAML::Node result(YAML::NodeType::Sequence);
        for (const int index : order)
        {
            result.push_back(YAML::Clone(index < 0 ? extra : list[index]));
        }
        return result;
    }

    YAML::Node Objects(YAML::Node data) { return data["scene"]["objects"]; }
}

TEST_CASE("text whose data did not change stays the same byte for byte")
{
    for (const std::string text : {scene, scene + "\n\n", scene.substr(0, scene.size() - 1), std::string("a: 1\r\n# b\r\nc: 2\r\n"),
                                   std::string("---\na: &x { b: 1 }\nc: *x\n"), std::string("a: |\n  one\n  # two\n")})
    {
        CHECK(Saved(text, [](YAML::Node) {}) == text);
    }
}

TEST_CASE("an edited value changes nothing else on its line")
{
    CHECK(Saved(scene, [](YAML::Node data) { Objects(data)[0]["transform"]["pos"]["y"] = 7.5; }) ==
          SceneWith("y: 2.0, z", "y: 7.5, z"));
    CHECK(Saved(scene, [](YAML::Node data) { Objects(data)[0]["components"][0]["shader"] = "Glow # 2.shader"; }) ==
          SceneWith("\"Basic.shader\"", "\"Glow # 2.shader\""));
    CHECK(Saved(scene, [](YAML::Node data) { Objects(data)[1]["mass"] = 12; }) == SceneWith("mass: 40.0", "mass: 12"));
    CHECK(Saved(scene, [](YAML::Node data) { data["scripts"][1] = "c.lua"; }) == SceneWith("\"b.lua\"", "\"c.lua\""));
}

TEST_CASE("new fields and objects go after the others, laid out like them")
{
    YAML::Node barrel;
    barrel["name"] = "barrel";
    barrel["transform"]["pos"]["x"] = 1;
    barrel["transform"]["pos"]["y"] = 0;
    CHECK(Saved(scene, [&](YAML::Node data) { Objects(data).push_back(barrel); }) ==
          SceneWith("      mass: 0.1\n",
                    "      mass: 0.1\n\n    - name: barrel\n      transform:\n        pos: { x: 1, y: 0 }\n"));
    CHECK(Saved(scene, [](YAML::Node data) { Objects(data)[0]["transform"]["pos"]["w"] = "a, b"; }) ==
          SceneWith("z: 3.0 }", "z: 3.0, w: \"a, b\" }"));
    CHECK(Saved(scene, [](YAML::Node data) { data["capabilities"]["input"] = true; }) == scene + "  input: true\n");
    CHECK(Saved("name: New\nobjects: []  # none yet\n", [&](YAML::Node data) { data["objects"].push_back(barrel); }) ==
          "name: New\nobjects:  # none yet\n  - name: barrel\n    transform:\n      pos: { x: 1, y: 0 }\n");
    // What was short where it came from stays short.
    CHECK(Saved("name: New\n", [](YAML::Node data) { data["needs"] = YAML::Load("{ stone: 2, wood: 1 }"); }) ==
          "name: New\nneeds: { stone: 2, wood: 1 }\n");
}

TEST_CASE("a removed entry takes its own comments along and leaves the others")
{
    const std::string crate = "    # Heavy\n    - name: \"crate\"\n      # Not tuned yet\n      mass: 40.0\n      model: \"cube.obj\"\n\n";
    CHECK(Saved(scene, [](YAML::Node data) { data["scene"]["objects"] = Reordered(Objects(data), {0, 2}); }) ==
          SceneWith(crate, ""));
    CHECK(Saved(scene, [](YAML::Node data) { Objects(data)[1].remove("mass"); }) ==
          SceneWith("      # Not tuned yet\n      mass: 40.0\n", ""));
    CHECK(Saved(scene, [](YAML::Node data) { data.remove("scripts"); }) ==
          SceneWith("# Loaded in order\nscripts:\n  - \"a.lua\"\n  - \"b.lua\"   # needs a\n\n", ""));
}

TEST_CASE("comments follow an entry that moves or gets another name")
{
    const std::string list = "effects:\n  # soft\n  - effect: Bloom\n    size: 1.0\n  - effect: Lines   # thin\n  - effect: Lines\n    count: 3   # wide\n";
    CHECK(Saved(list, [](YAML::Node data) { data["effects"] = Reordered(data["effects"], {2, 0, 1}); }) ==
          "effects:\n  - effect: Lines\n    count: 3   # wide\n  # soft\n  - effect: Bloom\n    size: 1.0\n  - effect: Lines   # thin\n");
    // One of two alike is removed and the other edited.
    CHECK(Saved(list, [](YAML::Node data)
    {
        data["effects"] = Reordered(data["effects"], {0, 2});
        data["effects"][1]["count"] = 4;
    }) == "effects:\n  # soft\n  - effect: Bloom\n    size: 1.0\n  - effect: Lines\n    count: 4   # wide\n");
    CHECK(Saved(scene, [](YAML::Node data) { Objects(data)[1]["name"] = "chest"; }) == SceneWith("\"crate\"", "\"chest\""));
    // A copy of an object is a new one, without the comments of the first.
    CHECK(Saved(scene, [](YAML::Node data)
    {
        YAML::Node copy = YAML::Clone(Objects(data)[1]);
        copy["name"] = "crate2";
        data["scene"]["objects"] = Reordered(Objects(data), {0, 1, -1, 2}, copy);
    }) == SceneWith("    - name: \"coin\"", "    - name: \"crate2\"\n      mass: 40.0\n      model: \"cube.obj\"\n\n    - name: \"coin\""));
}

TEST_CASE("other ways to write YAML survive an edit")
{
    const auto setB = [](YAML::Node data) { data["b"] = 2; };
    CHECK(Saved("a: 1 # x\r\nb: 1 # y\r\n", setB) == "a: 1 # x\r\nb: 2 # y\r\n");
    CHECK(Saved("\xEF\xBB\xBF" "b: 1 # y", setB) == "\xEF\xBB\xBF" "b: 2 # y\n");
    CHECK(Saved("a: |\n  text # not a comment\nb: 1\n", setB) == "a: |\n  text # not a comment\nb: 2\n");
    CHECK(Saved("a: 'it''s'\nb: 1\n", [](YAML::Node data) { data["a"] = "isn't"; }) == "a: 'isn''t'\nb: 1\n");
    CHECK(Saved("- - 1 # x\n  - 2\n- 3\n", [](YAML::Node data) { data[0][1] = 5; }) == "- - 1 # x\n  - 5\n- 3\n");
    // An alias keeps standing for its anchor until that value changes.
    const std::string shared = "size: &size { x: 1 }\n# same\nother: *size\nb: 1\n";
    CHECK(Saved(shared, setB) == "size: &size { x: 1 }\n# same\nother: *size\nb: 2\n");
    CHECK(Saved(shared, [](YAML::Node data) { data["size"]["x"] = 3; }) == "size: { x: 3 }\n# same\nother: { x: 3 }\nb: 1\n");
}

TEST_CASE("text is left alone when it can't hold the data")
{
    CHECK_FALSE(YamlText::Update("a: 1\n", YAML::Load("[1, 2]")).has_value());
    CHECK_FALSE(YamlText::Update("a: [1\n", YAML::Load("a: 1")).has_value());
    CHECK_FALSE(YamlText::Update("a: 1\n", YAML::Load("a: !color red")).has_value());
}
