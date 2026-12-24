/** @file EditorTemplateTests.cpp Template persistence tests. */
#include "editor/UITemplateManager.h"
#include "support/LoggedTestMain.h"
#include "support/TestFiles.h"
#include "util/FileIO.h"

#include <filesystem>
#include <string>

namespace fs = std::filesystem;

namespace
{
    /// The template manager pointed at empty temporary folders.
    struct TemplateFixture
    {
        TemporaryDirectory directory{"imhotep-template-test"};
        const fs::path &root = directory.Path();
        UITemplateManager &manager = UITemplateManager::GetInstance();
        std::string html, css, lua;

        TemplateFixture()
        {
            manager.Initialize((root / "templates").string(), (root / "styles").string(), (root / "state").string());
        }

        /// A template that cannot load must leave the open document alone.
        void ExpectPreserved(const std::string &name)
        {
            INFO("template name: ", name);
            html = "current HTML";
            css = "current CSS";
            lua = "current Lua";
            CHECK_MESSAGE(!manager.LoadTemplate(name, html, css, lua), "invalid load unexpectedly succeeded");
            CHECK_MESSAGE(html == "current HTML", "failed load replaced the open document");
            CHECK_MESSAGE(css == "current CSS", "failed load replaced the open document");
            CHECK_MESSAGE(lua == "current Lua", "failed load replaced the open document");
        }
    };
}

int main(int argc, char **argv)
{
    const TemporaryDirectory logs("imhotep-template-test-logs");
    return RunLoggedTests(argc, argv, (logs.Path() / "test.log").string());
}

TEST_CASE_FIXTURE(TemplateFixture, "Saved templates load back unchanged")
{
    REQUIRE_MESSAGE(manager.SaveTemplate("sample", "<p>Lorem ipsum</p>\n", "p { color: red; }\n", "return { data = {} }\n"),
                    "save failed");
    REQUIRE_MESSAGE(manager.LoadTemplate("sample", html, css, lua), "reload failed");
    CHECK_MESSAGE(html == "<p>Lorem ipsum</p>\n", "round trip changed content");
    CHECK_MESSAGE(css == "p { color: red; }\n", "round trip changed content");
    CHECK_MESSAGE(lua == "return { data = {} }\n", "round trip changed content");

    REQUIRE_MESSAGE(manager.SaveTemplate("sample", "", "", ""), "empty save failed");
    REQUIRE_MESSAGE(manager.LoadTemplate("sample", html, css, lua), "empty document could not be reopened");
    CHECK_MESSAGE(html.empty(), "empty round trip changed content");
    CHECK_MESSAGE(css.empty(), "empty round trip changed content");
    CHECK_MESSAGE(lua.empty(), "empty round trip changed content");
}

TEST_CASE_FIXTURE(TemplateFixture, "Style and state files are optional")
{
    REQUIRE_MESSAGE(FileIO::WriteTextFile((root / "templates/standalone.html").string(), "<div></div>"),
                    "fixture write failed");
    css = "old CSS";
    lua = "old Lua";
    REQUIRE_MESSAGE(manager.LoadTemplate("standalone", html, css, lua), "optional files should be optional");
    CHECK_MESSAGE(html == "<div></div>", "missing companion left stale content");
    CHECK_MESSAGE(css.empty(), "missing companion left stale content");
    CHECK_MESSAGE(lua.empty(), "missing companion left stale content");
}

TEST_CASE_FIXTURE(TemplateFixture, "A failed load keeps the open document")
{
    REQUIRE_MESSAGE(FileIO::WriteTextFile((root / "templates/standalone.html").string(), "<div></div>"),
                    "fixture write failed");
    ExpectPreserved("missing");
    fs::create_directories(root / "styles/standalone.css");
    ExpectPreserved("standalone");
    fs::remove(root / "styles/standalone.css");
    fs::create_directories(root / "state/standalone.lua");
    ExpectPreserved("standalone");
    fs::create_directory(root / "templates/directory.html");
    ExpectPreserved("directory");
}

TEST_CASE_FIXTURE(TemplateFixture, "Names cannot escape the template folder")
{
    REQUIRE_MESSAGE(FileIO::WriteTextFile((root / "outside.html").string(), "preserve"),
                    "outside fixture write failed");
    for (const std::string name : {"../outside", "", "nested/name"})
    {
        ExpectPreserved(name);
        CHECK_MESSAGE(!manager.SaveTemplate(name, "replace", "", ""), "invalid save accepted");
        CHECK_MESSAGE(!manager.DeleteTemplate(name), "invalid delete accepted");
        CHECK_MESSAGE(!manager.TemplateExists(name), "invalid lookup accepted");
    }
    CHECK_MESSAGE(FileIO::ReadTextFile((root / "outside.html").string()) == "preserve",
                  "invalid operation modified outside file");
}

TEST_CASE_FIXTURE(TemplateFixture, "A failed disk write is reported")
{
    REQUIRE_MESSAGE(FileIO::WriteTextFile((root / "blocked").string(), "file"), "failure fixture write failed");
    manager.Initialize((root / "blocked/templates").string(), (root / "blocked/styles").string(),
                       (root / "blocked/state").string());
    CHECK_MESSAGE(!manager.SaveTemplate("sample", "html", "css", "lua"), "failed disk write reported success");
}
