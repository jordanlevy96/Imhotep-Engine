/** @file EditorPreviewAssetTests.cpp Preview resource validation tests. */
#include "editor/SceneSession.h"
#include "util/Shader.h"
#include "util/Mesh.h"
#include "support/TestFiles.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>

namespace
{
    /// A scene with an unsaved edit, which a failed resource load must not lose.
    struct EditedSceneFixture
    {
        TemporaryDirectory directory{"imhotep-assets"};
        const std::filesystem::path &root = directory.Path();
        const std::string scene = (root / "scene.yaml").string();
        SceneSession session;
        std::string snapshot;

        EditedSceneFixture()
        {
            WriteFile(scene, "scene: {objects: [{name: light}]}\n");
            REQUIRE(session.Open(scene));
            REQUIRE(session.SetPosition("light", 1, 2, 3));
            snapshot = YAML::Dump(session.Snapshot());
        }

        /// Reopen the scene with a preview step that runs load, which must throw.
        template <typename Load>
        void Reject(const Load &load)
        {
            CHECK_MESSAGE(!session.Open(scene, true, [&](const YAML::Node &, std::string &)
                          {
                              load();
                              return true;
                          }),
                          "Invalid resource committed scene");
            CHECK_MESSAGE(session.IsDirty(), "Resource failure lost edited document");
            CHECK_MESSAGE(YAML::Dump(session.Snapshot()) == snapshot, "Resource failure lost edited document");
            CHECK_MESSAGE(session.GetPath() == scene, "Resource failure lost edited document");
        }
    };
}

TEST_CASE_FIXTURE(EditedSceneFixture, "Malformed or missing shaders and meshes keep the edited scene")
{
    const auto shader = root / "bad.shader";
    WriteFile(shader, "invalid text before section\n#shader vertex\n");
    Reject([&] { Shader resource(shader.string()); });
    WriteFile(shader, "#shader vertex\nvoid main() {}\n");
    Reject([&] { Shader resource(shader.string()); });
    const auto mesh = root / "bad.obj";
    WriteFile(mesh, "v 0 0 0\n");
    Reject([&] { Mesh resource(mesh.string()); });
    WriteFile(mesh, "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    Reject([&] { Mesh resource(mesh.string()); });
    Reject([&] { Mesh resource((root / "missing.obj").string()); });
}

TEST_CASE_FIXTURE(EditedSceneFixture, "A failed shader build frees its GL objects")
{
    // Simulate driver failures without a window or GL context; verify exception cleanup.
    static unsigned int nextShader = 0;
    static unsigned int failedShader = 0;
    static int deletedShaders = 0;
    static int deletedPrograms = 0;
    glad_glCreateShader = [](GLenum) -> GLuint { return ++nextShader; };
    glad_glShaderSource = [](GLuint, GLsizei, const GLchar *const *, const GLint *) {};
    glad_glCompileShader = [](GLuint) {};
    glad_glGetShaderiv = [](GLuint shaderId, GLenum, GLint *status) { *status = shaderId == failedShader ? GL_FALSE : GL_TRUE; };
    glad_glGetShaderInfoLog = [](GLuint, GLsizei, GLsizei *, GLchar *message) { message[0] = '\0'; };
    glad_glDeleteShader = [](GLuint) { ++deletedShaders; };
    glad_glCreateProgram = []() -> GLuint { return 10; };
    glad_glAttachShader = [](GLuint, GLuint) {};
    glad_glLinkProgram = [](GLuint) {};
    glad_glGetProgramiv = [](GLuint, GLenum, GLint *status) { *status = GL_FALSE; };
    glad_glGetProgramInfoLog = [](GLuint, GLsizei, GLsizei *, GLchar *message) { message[0] = '\0'; };
    glad_glDeleteProgram = [](GLuint) { ++deletedPrograms; };
    const auto shader = root / "good.shader";
    WriteFile(shader, "#shader vertex\nvoid main() {}\n#shader fragment\nvoid main() {}\n");
    for (unsigned int failAt : {1u, 2u, 0u})
    {
        nextShader = 0;
        deletedShaders = 0;
        deletedPrograms = 0;
        failedShader = failAt;
        Reject([&] { Shader resource(shader.string()); });
        INFO("failing shader: ", failAt);
        CHECK_MESSAGE(deletedShaders == (failAt == 1 ? 1 : 2), "Failed shader construction leaked GL objects");
        CHECK_MESSAGE(deletedPrograms == (failAt == 0 ? 1 : 0), "Failed shader construction leaked GL objects");
    }
}
