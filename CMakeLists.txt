cmake_minimum_required(VERSION 3.12)

# ============================================================================
# CMake Policies - Suppress development warnings
# ============================================================================
# CMP0135: Use download timestamp for FetchContent archives (new behavior)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
project(imhotep VERSION 0.1.0)

# MSVC: conformant preprocessor + large object file support
# /Zc:preprocessor: correct __VA_ARGS__ handling (required by Quill logging macros)
# /bigobj: ScriptManager.cpp exceeds default section limit
if(MSVC)
    add_compile_options(/Zc:preprocessor /bigobj)
    # Export all symbols from core.dll so MSVC generates the import library (.lib)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
endif()

set(IMHOTEP_GAME_NAME "imhotep" CACHE STRING "Output binary name")
set(IMHOTEP_GAME_CONFIG "games/vaporqube/conf/settings.yaml" CACHE STRING "Game config path relative to res/")

# Log verbosity (TraceL3, TraceL2, TraceL1, Debug, Info, Warning, Error, Critical, Off)
set(IMHOTEP_LOG_LEVEL "Info" CACHE STRING "Default log verbosity for Quill")

# Generate version header from CMake version
configure_file(
    "${CMAKE_SOURCE_DIR}/include/util/Version.h.in"
    "${CMAKE_SOURCE_DIR}/include/util/Version.h"
    @ONLY
)

# Reads parts of a scene file: environment, camera, effects and pictures, and the data tables. Without OpenGL, so tools and tests build it without core.
set(IMHOTEP_SCENE_ENVIRONMENT_SOURCES
    "src/systems/SceneEnvironment.cpp"
    "src/systems/SceneCamera.cpp"
    "src/systems/SceneFields.cpp"
    "src/systems/DataTables.cpp"
    "src/systems/SpriteSettings.cpp"
    "src/systems/SceneEffect.cpp"
    "src/systems/SkySun.cpp"
    "src/util/ResourceFolders.cpp"
    "src/util/ShaderMistakes.cpp"
    "src/util/ShaderSettings.cpp"
    "src/util/SourceText.cpp"
    "src/util/YamlText.cpp"
)

add_library(core SHARED
    "src/Camera.cpp"
    "src/controllers/EditorHost.cpp"
    "src/controllers/EngineCore.cpp"
    "src/controllers/Game.cpp"
    "src/controllers/PlayRun.cpp"
    "src/controllers/Registry.cpp"
    "src/controllers/ResourceManager.cpp"
    "src/controllers/ScriptManager.cpp"
    "src/controllers/WindowManager.cpp"
    "src/systems/Glow.cpp"
    "src/systems/HierarchySystem.cpp"
    "src/systems/RenderSystem.cpp"
    ${IMHOTEP_SCENE_ENVIRONMENT_SOURCES}
    "src/systems/DataTablesLua.cpp"
    "src/systems/ScreenEffects.cpp"
    "src/systems/SpritePlan.cpp"
    "src/systems/SpriteSystem.cpp"
    "src/systems/ScriptFields.cpp"
    "src/systems/SceneTransform.cpp"
    "src/systems/SceneTarget.cpp"
    "src/systems/DrawPlan.cpp"
    "src/systems/InstanceBuffer.cpp"
    "src/systems/ShadowMap.cpp"
    "src/systems/ShadowView.cpp"
    "src/systems/ScriptSystem.cpp"
    "src/systems/TweenSystem.cpp"
    "src/systems/HTMLRendererMT.cpp"
    "src/systems/ReactiveUI.cpp"
    "src/systems/LuaUIState.cpp"
    "src/systems/ExpressionCache.cpp"
    "src/systems/TemplateParser.cpp"
    "src/systems/SceneModule.cpp"
    "src/systems/SceneContext.cpp"
    "src/systems/SceneLoader.cpp"
    "src/systems/TerrainHeight.cpp"
    "src/systems/TiledBackgroundRenderer.cpp"
    "src/systems/SkyBackgroundRenderer.cpp"
    "src/systems/SplashScreen.cpp"
    "src/util/ConfigLoader.cpp"
    "src/util/CrashHandler.cpp"
    "src/util/FileIO.cpp"
    "src/util/PathResolver.cpp"
    "src/util/PlayLog.cpp"
    "src/util/FrameCapture.cpp"
    "src/perf/SystemTimings.cpp"
    "src/util/FrameTiming.cpp"
    "src/util/Logger.cpp"
    "src/util/Mesh.cpp"
    "src/util/SceneTraversal.cpp"
    "src/util/Shader.cpp"
    "src/util/SpriteSheet.cpp"
    "src/util/TransformUtils.cpp"
    "src/util/ViewLink.cpp"
    "external/glad/src/glad.c"
)

target_compile_definitions(core PUBLIC IMHOTEP_LOG_LEVEL_STR="${IMHOTEP_LOG_LEVEL}")

set(OpenGL_GL_PREFERENCE "GLVND")
find_package(OpenGL REQUIRED)
find_package(Freetype REQUIRED)

# Enable PIC for all submodules (required on Linux where they link into core.so)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_subdirectory(external/yaml-cpp)
add_subdirectory(external/sol2)
# Apple's headers have a nil of their own, so sol2 may leave sol::nil out there. Without it everywhere, sol::nil doesn't
# build on any system. Write sol::lua_nil.
target_compile_definitions(sol2 INTERFACE SOL_NO_NIL=1)
add_subdirectory(external/litehtml)

# Quill logging library (all platforms)
include(FetchContent)
set(QUILL_DISABLE_NON_PREFIXED_MACROS ON CACHE BOOL "Disable Quill's non-prefixed LOG_* macros" FORCE)
FetchContent_Declare(
    quill
    GIT_REPOSITORY https://github.com/odygrd/quill.git
    GIT_TAG        v11.0.2
)
FetchContent_MakeAvailable(quill)

FetchContent_Declare(
    GLFW
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.4
)
FetchContent_MakeAvailable(GLFW)

if(NOT APPLE AND NOT WIN32)
    target_link_libraries(core PRIVATE dl)
endif()

set(core_INCLUDE_DIRS
    include
    external/headers
    external/glm
    external/glad/include
    external/yaml-cpp/include
    external/litehtml/include
    ${FREETYPE_INCLUDE_DIRS}
)

set(core_LINKS
    yaml-cpp::yaml-cpp
    litehtml
    quill::quill
    ${OPENGL_LIBRARIES}
    ${FREETYPE_LIBRARIES}
)

target_include_directories(core PUBLIC ${core_INCLUDE_DIRS})
target_link_libraries(core PUBLIC ${core_LINKS})
# PRIVATE: only WindowManager.cpp uses GLFW, so nothing that links core can include or call it.
target_link_libraries(core PRIVATE glfw)
if(WIN32)
    target_link_libraries(core PRIVATE dbghelp) # CrashHandler stack symbolization
endif()

# ============================================================================
# Lua Scripting - Game logic and UI
# ============================================================================
message(STATUS "Configuring Lua scripting")
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build as static library" FORCE)
add_subdirectory(external/lua-cmake)
# Lua seeds its string hashes from the clock and a heap address, so pairs() visits string keys in a
# different order on every run and a seeded run can't repeat. Any constant fixes that: this macro makes
# lstate.c's luai_makeseed(L) read sizeof(L).
target_compile_definitions(lua PRIVATE luai_makeseed=sizeof)
target_include_directories(core PUBLIC
    external/lua-cmake
    external/lua-cmake/upstream
    external/sol2/include/sol
)
target_link_libraries(core PUBLIC lua sol2)
target_compile_definitions(core PUBLIC USE_LUA_SCRIPTING)

# ============================================================================
# Python Scripting - Data analytics, etc.
# ============================================================================
option(IMHOTEP_ENABLE_PYTHON "Enable Python scripting" ON)

if(IMHOTEP_ENABLE_PYTHON)
# NOTE: You may see linker warnings about '/usr/local/opt/openssl@1.1/lib' not found.
# This is harmless - it comes from the Python library's embedded link flags and
# the path may not exist on all systems. The warning can be ignored.
#
message(STATUS "")
message(STATUS "=== Configuring Python Scripting ===")

# Detect target architecture
if(APPLE)
    execute_process(
        COMMAND uname -m
        OUTPUT_VARIABLE IMHOTEP_HOST_ARCH
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    message(STATUS "Host architecture: ${IMHOTEP_HOST_ARCH}")
endif()

# Find Python - priority order:
# 1. Explicitly specified Python3_EXECUTABLE (cmake -DPython3_EXECUTABLE=...)
# 2. Conda environment (if CONDA_PREFIX set)
# 3. Homebrew ARM64 Python (on Apple Silicon)
# 4. System Python (find_package fallback)

set(CONDA_PREFIX $ENV{CONDA_PREFIX})
set(IMHOTEP_PYTHON_SOURCE "unknown")

if(Python3_EXECUTABLE)
    # User explicitly specified Python - use it
    message(STATUS "Using user-specified Python: ${Python3_EXECUTABLE}")
    set(IMHOTEP_PYTHON_SOURCE "user-specified")

elseif(CONDA_PREFIX)
    # Conda environment active
    message(STATUS "Conda environment detected: ${CONDA_PREFIX}")
    set(Python3_ROOT_DIR "${CONDA_PREFIX}")
    set(Python3_EXECUTABLE "${CONDA_PREFIX}/bin/python")
    set(IMHOTEP_PYTHON_SOURCE "conda")

elseif(APPLE AND IMHOTEP_HOST_ARCH STREQUAL "arm64")
    # Apple Silicon without conda - look for Homebrew ARM64 Python
    message(STATUS "Apple Silicon detected, searching for ARM64 Python...")

    # Common Homebrew ARM64 Python locations
    set(HOMEBREW_PYTHON_VERSIONS "3.13" "3.12" "3.11")
    set(HOMEBREW_PYTHON_FOUND FALSE)

    foreach(PYVER IN LISTS HOMEBREW_PYTHON_VERSIONS)
        set(HOMEBREW_PYTHON_PATH "/opt/homebrew/opt/python@${PYVER}")
        set(HOMEBREW_PYTHON_EXE "${HOMEBREW_PYTHON_PATH}/bin/python${PYVER}")
        set(HOMEBREW_PYTHON_FW "${HOMEBREW_PYTHON_PATH}/Frameworks/Python.framework/Versions/${PYVER}")

        if(EXISTS "${HOMEBREW_PYTHON_EXE}" AND EXISTS "${HOMEBREW_PYTHON_FW}/include/python${PYVER}")
            message(STATUS "Found Homebrew Python ${PYVER} at: ${HOMEBREW_PYTHON_PATH}")

            # Verify it's actually ARM64
            execute_process(
                COMMAND file "${HOMEBREW_PYTHON_FW}/Python"
                OUTPUT_VARIABLE PYTHON_ARCH_CHECK
                OUTPUT_STRIP_TRAILING_WHITESPACE
            )

            if(PYTHON_ARCH_CHECK MATCHES "arm64")
                message(STATUS "Verified: Python ${PYVER} is ARM64")
                set(Python3_EXECUTABLE "${HOMEBREW_PYTHON_EXE}")
                set(Python3_LIBRARY "${HOMEBREW_PYTHON_FW}/lib/libpython${PYVER}.dylib")
                set(Python3_INCLUDE_DIR "${HOMEBREW_PYTHON_FW}/include/python${PYVER}")
                set(Python3_ROOT_DIR "${HOMEBREW_PYTHON_PATH}")
                set(HOMEBREW_PYTHON_FOUND TRUE)
                set(IMHOTEP_PYTHON_SOURCE "homebrew-arm64")
                break()
            else()
                message(STATUS "Skipping: Python ${PYVER} at ${HOMEBREW_PYTHON_PATH} is not ARM64")
            endif()
        endif()
    endforeach()

    if(NOT HOMEBREW_PYTHON_FOUND)
        message(WARNING "")
        message(WARNING "=== ARM64 Python Not Found ===")
        message(WARNING "On Apple Silicon, you need ARM64 Python. Install with:")
        message(WARNING "  brew install python@3.13")
        message(WARNING "")
        message(WARNING "Or specify Python explicitly:")
        message(WARNING "  cmake -DPython3_EXECUTABLE=/path/to/python3 ..")
        message(WARNING "")
        message(WARNING "Falling back to system Python (may cause architecture mismatch)...")
        set(IMHOTEP_PYTHON_SOURCE "system-fallback")
    endif()

else()
    message(STATUS "Using system Python (find_package)")
    set(IMHOTEP_PYTHON_SOURCE "system")
endif()

# Now find_package will use the hints we've set above
find_package(Python3 COMPONENTS Interpreter Development Development.Embed REQUIRED)

# Verify architecture match on Apple Silicon
if(APPLE AND IMHOTEP_HOST_ARCH STREQUAL "arm64")
    execute_process(
        COMMAND file "${Python3_LIBRARIES}"
        OUTPUT_VARIABLE PYTHON_LIB_ARCH
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )

    if(PYTHON_LIB_ARCH MATCHES "x86_64" AND NOT PYTHON_LIB_ARCH MATCHES "arm64")
        message(FATAL_ERROR "")
        message(FATAL_ERROR "=== ARCHITECTURE MISMATCH ===")
        message(FATAL_ERROR "Found x86_64 Python but building for ARM64!")
        message(FATAL_ERROR "Python library: ${Python3_LIBRARIES}")
        message(FATAL_ERROR "")
        message(FATAL_ERROR "Solutions:")
        message(FATAL_ERROR "1. Install ARM64 Python: brew install python@3.13")
        message(FATAL_ERROR "2. Specify ARM64 Python explicitly:")
        message(FATAL_ERROR "   cmake -DPython3_EXECUTABLE=/opt/homebrew/bin/python3.13 \\")
        message(FATAL_ERROR "         -DPython3_LIBRARY=/opt/homebrew/opt/python@3.13/Frameworks/Python.framework/Versions/3.13/lib/libpython3.13.dylib \\")
        message(FATAL_ERROR "         -DPython3_INCLUDE_DIR=/opt/homebrew/opt/python@3.13/Frameworks/Python.framework/Versions/3.13/include/python3.13 \\")
        message(FATAL_ERROR "         ..")
        message(FATAL_ERROR "3. Use a conda environment with ARM64 Python")
        message(FATAL_ERROR "")
    endif()
endif()

# Try to find pybind11 as a system package first, fall back to submodule
find_package(pybind11 CONFIG QUIET)
if(NOT pybind11_FOUND)
    message(STATUS "pybind11: using submodule (not found in system)")
    add_subdirectory(external/pybind11)
else()
    message(STATUS "pybind11: using system installation at ${pybind11_DIR}")
endif()

# Summary
message(STATUS "")
message(STATUS "Python Configuration Summary:")
message(STATUS "  Source:       ${IMHOTEP_PYTHON_SOURCE}")
message(STATUS "  Executable:   ${Python3_EXECUTABLE}")
message(STATUS "  Version:      ${Python3_VERSION}")
message(STATUS "  Include dirs: ${Python3_INCLUDE_DIRS}")
message(STATUS "  Libraries:    ${Python3_LIBRARIES}")
message(STATUS "")

# pybind11's add_subdirectory already sets up include paths
target_include_directories(core PUBLIC ${Python3_INCLUDE_DIRS})
target_link_libraries(core PUBLIC pybind11::embed ${Python3_LIBRARIES})
target_compile_definitions(core PUBLIC USE_PYTHON_SCRIPTING)

# Create minimal Python module for data export
pybind11_add_module(engine src/controllers/python/engine_bindings.cpp)
target_link_libraries(engine PUBLIC core)

# In-process Python adapter for the editor's authored-scene session API.
pybind11_add_module(imhotep_scene_session
    "src/editor/python/scene_session_bindings.cpp"
    "src/editor/SceneDocument.cpp"
    ${IMHOTEP_SCENE_ENVIRONMENT_SOURCES}
    "src/editor/SceneSession.cpp"
)
target_include_directories(imhotep_scene_session PRIVATE include ${core_INCLUDE_DIRS})
target_link_libraries(imhotep_scene_session PRIVATE yaml-cpp::yaml-cpp)

endif() # IMHOTEP_ENABLE_PYTHON

add_executable(imhotep
    "src/main.cpp"
    "src/games/vaporqube/VaporQubeTests.cpp"
)
set_target_properties(imhotep PROPERTIES OUTPUT_NAME "${IMHOTEP_GAME_NAME}")
target_compile_definitions(imhotep PRIVATE IMHOTEP_GAME_CONFIG="${IMHOTEP_GAME_CONFIG}")
target_link_libraries(imhotep PRIVATE core)
# Export executable symbols so crash stack traces can name functions defined in main.cpp
set_target_properties(imhotep PROPERTIES ENABLE_EXPORTS ON)

# Editor executable
set(IMHOTEP_EDITOR_SOURCES
    "src/editor/Editor.cpp"
    "src/editor/EditorCamera.cpp"
    "src/editor/EditorColorPick.cpp"
    "src/editor/EditorPlay.cpp"
    "src/editor/EditorTables.cpp"
    "src/editor/EditorUIView.cpp"
    "src/editor/SceneViewport.cpp"
    "src/editor/CodeBox.cpp"
    "src/editor/CodeLanguage.cpp"
    "src/editor/CodePanel.cpp"
    "src/editor/ColorText.cpp"
    "src/editor/EditorUIElement.cpp"
    "src/editor/EffectSettings.cpp"
    "src/editor/ElementHandles.cpp"
    "src/editor/ElementStyle.cpp"
    "src/editor/GameView.cpp"
    "src/editor/LightSettings.cpp"
    "src/editor/PageCode.cpp"
    "src/editor/PageElements.cpp"
    "src/editor/PageSource.cpp"
    "src/editor/PictureSettings.cpp"
    "src/editor/PictureThumbnail.cpp"
    "src/editor/ScriptPreview.cpp"
    "src/editor/SettingControl.cpp"
    "src/editor/SelectionOutline.cpp"
    "src/editor/ScreenLines.cpp"
    "src/editor/StyleText.cpp"
    "src/editor/TableEdit.cpp"
    "src/editor/TransformGizmo.cpp"
    "src/editor/UIPage.cpp"
    "src/editor/UITemplateManager.cpp"
    "src/editor/SceneDocument.cpp"
    "src/editor/SceneSession.cpp"
    "src/editor/PlaySession.cpp"
    "src/editor/EditorSnapshotIpc.cpp"
    "src/util/OpenInCodeEditor.cpp"
)
add_executable(imhotep-editor "src/editor/main.cpp" ${IMHOTEP_EDITOR_SOURCES})
target_link_libraries(imhotep-editor PRIVATE core)
set_target_properties(imhotep-editor PROPERTIES ENABLE_EXPORTS ON)
target_compile_definitions(imhotep-editor PRIVATE IMHOTEP_PLAY_EXECUTABLE="$<TARGET_FILE:imhotep>")
add_dependencies(imhotep-editor imhotep)
target_include_directories(imhotep-editor PRIVATE ${core_INCLUDE_DIRS})

# Headless scene inspection and checking (--check), used by the read-only local MCP server.
# Lua is linked only to parse scripts; none run.
add_executable(imhotep-scene-inspect
    "src/mcp/SceneInspect.cpp"
    "src/mcp/SceneCheck.cpp"
    "src/editor/SceneDocument.cpp"
    ${IMHOTEP_SCENE_ENVIRONMENT_SOURCES}
)
target_include_directories(imhotep-scene-inspect PRIVATE include ${core_INCLUDE_DIRS})
target_link_libraries(imhotep-scene-inspect PRIVATE yaml-cpp::yaml-cpp lua)

# Stress scene with per-system timings, used by the MCP run_stress_benchmark tool.
# Headless by default; --render also times drawing (needs a display).
add_executable(imhotep-stress-bench
    "src/perf/StressBenchmarkMain.cpp"
    "src/perf/StressBenchmark.cpp"
    "src/perf/StressRender.cpp"
    "src/perf/StressScene.cpp"
)
target_link_libraries(imhotep-stress-bench PRIVATE core)

# Belts and machines on a grid (include/gridsim). Uses no other part of the engine.
option(IMHOTEP_BUILD_GRIDSIM "Build the grid simulation" ON)
if(IMHOTEP_BUILD_GRIDSIM)
    add_library(imhotep_gridsim STATIC
        "src/gridsim/BeltLine.cpp"
        "src/gridsim/Catalog.cpp"
        "src/gridsim/GridSim.cpp"
        "src/gridsim/GridSimEdit.cpp"
        "src/gridsim/GridSimSave.cpp"
        "src/gridsim/GridWalker.cpp"
    )
    target_include_directories(imhotep_gridsim PUBLIC include)

    # Machine files in Lua, and the GridSim type for scripts.
    add_library(imhotep_gridsim_lua STATIC "src/gridsim/GridSimLua.cpp")
    target_include_directories(imhotep_gridsim_lua PUBLIC
        external/lua-cmake
        external/lua-cmake/upstream
        external/sol2/include
        external/sol2/include/sol
    )
    target_link_libraries(imhotep_gridsim_lua PUBLIC imhotep_gridsim lua sol2)
    target_link_libraries(core PRIVATE imhotep_gridsim_lua)
    target_compile_definitions(core PRIVATE IMHOTEP_GRIDSIM)

    # Builds a large grid and prints how long its steps take, as JSON.
    add_executable(imhotep-grid-bench "src/perf/GridBench.cpp" "src/perf/SystemTimings.cpp")
    target_link_libraries(imhotep-grid-bench PRIVATE imhotep_gridsim)
endif()

# Plain shapes for the pictures demo and its tests. The repository holds no made-up artwork, so the build draws them.
add_executable(imhotep-placeholder-pictures "src/tools/PlaceholderPictures.cpp")
target_include_directories(imhotep-placeholder-pictures PRIVATE ${core_INCLUDE_DIRS})
set(IMHOTEP_PLACEHOLDER_PICTURES ${CMAKE_SOURCE_DIR}/res/textures/placeholders)
add_custom_command(
    OUTPUT ${IMHOTEP_PLACEHOLDER_PICTURES}/belt.png ${IMHOTEP_PLACEHOLDER_PICTURES}/crate.png
           ${IMHOTEP_PLACEHOLDER_PICTURES}/figure.png ${IMHOTEP_PLACEHOLDER_PICTURES}/floor.png
           ${IMHOTEP_PLACEHOLDER_PICTURES}/tower.png
    COMMAND imhotep-placeholder-pictures ${IMHOTEP_PLACEHOLDER_PICTURES}
    DEPENDS imhotep-placeholder-pictures
    COMMENT "Drawing the placeholder pictures")
add_custom_target(placeholder-pictures ALL DEPENDS ${IMHOTEP_PLACEHOLDER_PICTURES}/belt.png)

# ============================================================================
# Automated Tests
# ============================================================================
option(IMHOTEP_BUILD_TESTS "Build automated tests (CTests)" ON)

if(IMHOTEP_BUILD_TESTS)
    enable_testing()

    # C++ test framework, plus the runner and helpers every test executable shares (tests/support).
    set(DOCTEST_NO_INSTALL ON CACHE BOOL "Keep doctest out of install packages" FORCE)
    set(DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF CACHE BOOL "tests/support provides main()" FORCE)
    FetchContent_Declare(
        doctest
        GIT_REPOSITORY https://github.com/doctest/doctest.git
        GIT_TAG        v2.5.3
    )
    FetchContent_MakeAvailable(doctest)
    add_library(imhotep_test_support STATIC
        "tests/support/DoctestImpl.cpp"
        "tests/support/DoctestMain.cpp"
    )
    target_include_directories(imhotep_test_support PUBLIC tests)
    target_link_libraries(imhotep_test_support PUBLIC doctest::doctest)

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME mcp.scene-inspect-boundaries
            COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/SceneInspectTests.py" "$<TARGET_FILE:imhotep-scene-inspect>")
    endif()

    add_executable(imhotep-stress-bench-tests
        "tests/StressBenchmarkTests.cpp"
        "src/perf/StressBenchmark.cpp"
        "src/perf/StressRender.cpp"
        "src/perf/StressScene.cpp"
    )
    target_link_libraries(imhotep-stress-bench-tests PRIVATE imhotep_test_support core)
    add_test(NAME perf.stress-benchmark COMMAND imhotep-stress-bench-tests)
    if(Python3_Interpreter_FOUND)
        add_test(NAME perf.stress-bench-cli
            COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/StressBenchCliTests.py" "$<TARGET_FILE:imhotep-stress-bench>")
        # --render opens a window, so it runs with the render tests (a display or xvfb-run).
        add_test(NAME perf.stress-bench-render
            COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/StressBenchRenderTests.py" "$<TARGET_FILE:imhotep-stress-bench>")
        set_tests_properties(perf.stress-bench-render PROPERTIES
            LABELS render
            TIMEOUT 90
            SKIP_REGULAR_EXPRESSION "RENDER_TEST_SKIPPED")
        if(NOT APPLE AND NOT WIN32)
            set_tests_properties(perf.stress-bench-render PROPERTIES
                ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe")
        endif()
    endif()

    add_executable(imhotep-game-tests
        "tests/GameLuaTests.cpp"
    )
    target_include_directories(imhotep-game-tests PRIVATE
        external/sol2/include
        external/lua-cmake/upstream
    )
    target_link_libraries(imhotep-game-tests PRIVATE
        imhotep_test_support
        lua
        sol2
    )
    target_compile_definitions(imhotep-game-tests PRIVATE
        IMHOTEP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )

    add_test(
        NAME vaporqube.lua.behavior
        COMMAND imhotep-game-tests
    )

    # Engine C++ unit tests (headless — ExpressionCache + FrameTiming)
    add_executable(imhotep-engine-tests
        "tests/EngineUnitTests.cpp"
        "src/systems/ExpressionCache.cpp"
        "src/systems/SceneModule.cpp"
        "src/util/FrameTiming.cpp"
        "src/util/Logger.cpp"
    )
    target_include_directories(imhotep-engine-tests PRIVATE
        include
        external/glm
        external/glad/include
        external/headers
        external/yaml-cpp/include
        external/sol2/include
        external/lua-cmake/upstream
    )
    target_link_libraries(imhotep-engine-tests PRIVATE
        imhotep_test_support
        lua
        sol2
        quill::quill
    )
    target_compile_definitions(imhotep-engine-tests PRIVATE
        IMHOTEP_LOG_LEVEL_STR="${IMHOTEP_LOG_LEVEL}"
        IMHOTEP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )

    add_test(
        NAME engine.unit
        COMMAND imhotep-engine-tests
    )

    if(UNIX)
        add_executable(imhotep-crash-handler-tests "tests/CrashHandlerTests.cpp")
        target_link_libraries(imhotep-crash-handler-tests PRIVATE imhotep_test_support core)
        set_target_properties(imhotep-crash-handler-tests PROPERTIES ENABLE_EXPORTS ON)
        add_test(NAME engine.crash-handler COMMAND imhotep-crash-handler-tests
                 WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
        set_tests_properties(engine.crash-handler PROPERTIES TIMEOUT 30)
    endif()

    add_executable(imhotep-screen-to-ground-tests "tests/ScreenToGroundTests.cpp")
    target_link_libraries(imhotep-screen-to-ground-tests PRIVATE imhotep_test_support core)
    add_test(NAME engine.screen-to-ground COMMAND imhotep-screen-to-ground-tests)

    add_executable(imhotep-scenario-input-tests "tests/ScenarioInputTests.cpp")
    target_link_libraries(imhotep-scenario-input-tests PRIVATE imhotep_test_support core)
    add_test(NAME engine.scenario-input COMMAND imhotep-scenario-input-tests)

    add_executable(imhotep-window-manager-tests "tests/WindowManagerTests.cpp")
    target_link_libraries(imhotep-window-manager-tests PRIVATE imhotep_test_support core)
    # GLFW's key codes, not its functions: the header without the library.
    target_include_directories(imhotep-window-manager-tests PRIVATE
        $<TARGET_PROPERTY:glfw,INTERFACE_INCLUDE_DIRECTORIES>)
    add_test(NAME engine.window-manager COMMAND imhotep-window-manager-tests)

    add_executable(imhotep-registry-liveness-tests
        "tests/RegistryLivenessTests.cpp"
    )
    target_link_libraries(imhotep-registry-liveness-tests PRIVATE imhotep_test_support core)

    add_test(
        NAME engine.registry-liveness
        COMMAND imhotep-registry-liveness-tests
    )

    add_executable(imhotep-sparse-set-tests "tests/SparseSetTests.cpp")
    target_include_directories(imhotep-sparse-set-tests PRIVATE include)
    target_link_libraries(imhotep-sparse-set-tests PRIVATE imhotep_test_support)
    add_test(NAME engine.sparse-set COMMAND imhotep-sparse-set-tests)

    if(IMHOTEP_BUILD_GRIDSIM)
        add_executable(imhotep-gridsim-tests "tests/BeltLineTests.cpp" "tests/GridSimTests.cpp" "tests/GridWalkerTests.cpp")
        target_link_libraries(imhotep-gridsim-tests PRIVATE imhotep_test_support imhotep_gridsim)
        add_test(NAME engine.gridsim COMMAND imhotep-gridsim-tests)
        add_executable(imhotep-gridsim-lua-tests "tests/GridSimLuaTests.cpp")
        target_link_libraries(imhotep-gridsim-lua-tests PRIVATE imhotep_test_support imhotep_gridsim_lua)
        target_compile_definitions(imhotep-gridsim-lua-tests PRIVATE IMHOTEP_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
        add_test(NAME engine.gridsim-lua COMMAND imhotep-gridsim-lua-tests)
        if(Python3_Interpreter_FOUND)
            add_test(NAME perf.grid-bench-cli
                COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/GridBenchCliTests.py" "$<TARGET_FILE:imhotep-grid-bench>")
        endif()
    endif()

    if(IMHOTEP_ENABLE_PYTHON)
        add_executable(imhotep-python-bindings-tests "tests/PythonBindingsTests.cpp")
        target_link_libraries(imhotep-python-bindings-tests PRIVATE imhotep_test_support core)
        target_compile_definitions(imhotep-python-bindings-tests PRIVATE
            IMHOTEP_ENGINE_MODULE_DIR="$<TARGET_FILE_DIR:engine>")
        add_dependencies(imhotep-python-bindings-tests engine)
        add_test(NAME engine.python-bindings COMMAND imhotep-python-bindings-tests)
    endif()

    add_executable(imhotep-registry-iteration-tests "tests/RegistryIterationTests.cpp")
    target_link_libraries(imhotep-registry-iteration-tests PRIVATE imhotep_test_support core)
    add_test(NAME engine.registry-iteration COMMAND imhotep-registry-iteration-tests)

    add_executable(imhotep-resource-folders-tests "tests/ResourceFoldersTests.cpp" "src/util/ResourceFolders.cpp")
    target_include_directories(imhotep-resource-folders-tests PRIVATE include)
    target_link_libraries(imhotep-resource-folders-tests PRIVATE imhotep_test_support)
    add_test(NAME engine.resource-folders COMMAND imhotep-resource-folders-tests)

    add_executable(imhotep-game-clock-tests "tests/GameClockTests.cpp")
    target_link_libraries(imhotep-game-clock-tests PRIVATE imhotep_test_support core)
    add_test(NAME engine.game-clock COMMAND imhotep-game-clock-tests)

    add_executable(imhotep-terrain-height-tests "tests/TerrainHeightTests.cpp")
    target_link_libraries(imhotep-terrain-height-tests PRIVATE imhotep_test_support core)
    add_test(NAME engine.terrain-height COMMAND imhotep-terrain-height-tests)

    add_executable(imhotep-terrain-panel-tests "tests/TerrainPanelTests.cpp")
    target_link_libraries(imhotep-terrain-panel-tests PRIVATE imhotep_test_support core)
    target_compile_definitions(imhotep-terrain-panel-tests PRIVATE IMHOTEP_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME engine.terrain-panel COMMAND imhotep-terrain-panel-tests)

    add_executable(imhotep-script-preview-tests
        "tests/ScriptPreviewTests.cpp"
        "src/editor/ColorText.cpp"
        "src/editor/EffectSettings.cpp"
        "src/editor/LightSettings.cpp"
        "src/editor/PictureSettings.cpp"
        "src/editor/ScriptPreview.cpp"
        "src/editor/SettingControl.cpp"
        "src/editor/SceneDocument.cpp"
    )
    target_link_libraries(imhotep-script-preview-tests PRIVATE imhotep_test_support core)
    target_compile_definitions(imhotep-script-preview-tests PRIVATE IMHOTEP_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME editor.script-preview COMMAND imhotep-script-preview-tests)

    add_executable(imhotep-script-manager-shutdown-tests
        "tests/ScriptManagerShutdownTests.cpp"
    )
    target_link_libraries(imhotep-script-manager-shutdown-tests PRIVATE imhotep_test_support core)
    add_test(NAME engine.script-manager-shutdown COMMAND imhotep-script-manager-shutdown-tests)

    add_executable(imhotep-registry-lighting-tests "tests/RegistryLightingTests.cpp")
    target_link_libraries(imhotep-registry-lighting-tests PRIVATE imhotep_test_support core)
    add_test(NAME engine.registry-lighting COMMAND imhotep-registry-lighting-tests)

    add_executable(imhotep-scene-environment-tests "tests/SceneEnvironmentTests.cpp" "tests/SceneCameraTests.cpp" "tests/SkySunTests.cpp"
        "tests/SpriteTests.cpp" "src/systems/SpritePlan.cpp"
        ${IMHOTEP_SCENE_ENVIRONMENT_SOURCES})
    target_include_directories(imhotep-scene-environment-tests PRIVATE include ${core_INCLUDE_DIRS})
    target_link_libraries(imhotep-scene-environment-tests PRIVATE imhotep_test_support yaml-cpp::yaml-cpp)
    add_test(NAME engine.scene-environment COMMAND imhotep-scene-environment-tests)

    add_executable(imhotep-data-tables-tests "tests/DataTablesTests.cpp")
    target_link_libraries(imhotep-data-tables-tests PRIVATE imhotep_test_support core)
    target_compile_definitions(imhotep-data-tables-tests PRIVATE IMHOTEP_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME engine.data-tables COMMAND imhotep-data-tables-tests)

    add_executable(imhotep-table-edit-tests
        "tests/TableEditTests.cpp"
        "src/editor/ColorText.cpp"
        "src/editor/PictureSettings.cpp"
        "src/editor/SceneDocument.cpp"
        "src/editor/SettingControl.cpp"
        "src/editor/TableEdit.cpp"
    )
    target_link_libraries(imhotep-table-edit-tests PRIVATE imhotep_test_support core)
    add_test(NAME editor.table-edit COMMAND imhotep-table-edit-tests)

    add_executable(imhotep-shadow-view-tests "tests/ShadowViewTests.cpp" "src/systems/ShadowView.cpp")
    target_include_directories(imhotep-shadow-view-tests PRIVATE include ${core_INCLUDE_DIRS})
    target_link_libraries(imhotep-shadow-view-tests PRIVATE imhotep_test_support)
    add_test(NAME engine.shadow-view COMMAND imhotep-shadow-view-tests)

    add_executable(imhotep-draw-plan-tests "tests/DrawPlanTests.cpp" "src/systems/DrawPlan.cpp")
    target_include_directories(imhotep-draw-plan-tests PRIVATE include ${core_INCLUDE_DIRS})
    target_link_libraries(imhotep-draw-plan-tests PRIVATE imhotep_test_support)
    add_test(NAME engine.draw-plan COMMAND imhotep-draw-plan-tests)

    add_executable(imhotep-editor-camera-tests "tests/EditorCameraTests.cpp" "src/editor/EditorCamera.cpp")
    target_link_libraries(imhotep-editor-camera-tests PRIVATE imhotep_test_support core)
    add_test(NAME editor.camera COMMAND imhotep-editor-camera-tests)

    add_executable(imhotep-code-box-tests "tests/CodeBoxTests.cpp" "src/editor/CodeBox.cpp")
    target_include_directories(imhotep-code-box-tests PRIVATE include ${core_INCLUDE_DIRS})
    target_link_libraries(imhotep-code-box-tests PRIVATE imhotep_test_support)
    add_test(NAME editor.code-box COMMAND imhotep-code-box-tests)

    add_executable(imhotep-style-text-tests "tests/StyleTextTests.cpp" "src/editor/StyleText.cpp")
    target_include_directories(imhotep-style-text-tests PRIVATE include)
    target_link_libraries(imhotep-style-text-tests PRIVATE imhotep_test_support)
    add_test(NAME editor.style-text COMMAND imhotep-style-text-tests)

    add_executable(imhotep-element-style-tests
        "tests/ColorTextTests.cpp"
        "tests/ElementStyleTests.cpp"
        "src/editor/ColorText.cpp"
        "src/editor/ElementHandles.cpp"
        "src/editor/ElementStyle.cpp"
        "src/editor/PageCode.cpp"
        "src/editor/PageElements.cpp"
        "src/editor/PageSource.cpp"
        "src/editor/SceneDocument.cpp"
        "src/editor/SettingControl.cpp"
        "src/editor/StyleText.cpp"
    )
    target_link_libraries(imhotep-element-style-tests PRIVATE imhotep_test_support core)
    add_test(NAME editor.element-style COMMAND imhotep-element-style-tests)

    add_executable(imhotep-transform-gizmo-tests "tests/TransformGizmoTests.cpp" "src/editor/TransformGizmo.cpp")
    target_link_libraries(imhotep-transform-gizmo-tests PRIVATE imhotep_test_support core)
    add_test(NAME editor.gizmo COMMAND imhotep-transform-gizmo-tests)

    add_executable(imhotep-editor-template-tests
        "tests/EditorTemplateTests.cpp"
        "src/editor/UITemplateManager.cpp"
        "src/util/FileIO.cpp"
        "src/util/Logger.cpp"
    )
    target_include_directories(imhotep-editor-template-tests PRIVATE include)
    target_link_libraries(imhotep-editor-template-tests PRIVATE imhotep_test_support quill::quill)
    add_test(NAME editor.templates COMMAND imhotep-editor-template-tests)

    add_executable(imhotep-yaml-text-tests "tests/YamlTextTests.cpp" "src/util/YamlText.cpp")
    target_include_directories(imhotep-yaml-text-tests PRIVATE include)
    target_link_libraries(imhotep-yaml-text-tests PRIVATE imhotep_test_support yaml-cpp::yaml-cpp)
    add_test(NAME engine.yaml-text COMMAND imhotep-yaml-text-tests)

    add_executable(imhotep-editor-scene-tests
        "tests/EditorSceneDocumentTests.cpp"
        "src/editor/SceneDocument.cpp"
        ${IMHOTEP_SCENE_ENVIRONMENT_SOURCES}
        "src/editor/SceneSession.cpp"
    )
    target_include_directories(imhotep-editor-scene-tests PRIVATE include ${core_INCLUDE_DIRS})
    target_link_libraries(imhotep-editor-scene-tests PRIVATE imhotep_test_support yaml-cpp::yaml-cpp)
    target_compile_definitions(imhotep-editor-scene-tests PRIVATE
        IMHOTEP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    add_test(NAME editor.scene-document COMMAND imhotep-editor-scene-tests)

    add_executable(imhotep-editor-scene-mutation-tests
        "tests/EditorSceneMutationTests.cpp"
        "src/editor/SceneDocument.cpp"
        ${IMHOTEP_SCENE_ENVIRONMENT_SOURCES}
        "src/editor/SceneSession.cpp"
    )
    target_include_directories(imhotep-editor-scene-mutation-tests PRIVATE include ${core_INCLUDE_DIRS})
    target_link_libraries(imhotep-editor-scene-mutation-tests PRIVATE imhotep_test_support yaml-cpp::yaml-cpp)
    add_test(NAME editor.scene-session-mutation COMMAND imhotep-editor-scene-mutation-tests)

    add_executable(imhotep-editor-snapshot-tests "tests/EditorSnapshotTests.cpp" ${IMHOTEP_EDITOR_SOURCES})
    target_include_directories(imhotep-editor-snapshot-tests PRIVATE ${core_INCLUDE_DIRS})
    target_link_libraries(imhotep-editor-snapshot-tests PRIVATE imhotep_test_support core)
    target_compile_definitions(imhotep-editor-snapshot-tests PRIVATE
        IMHOTEP_PLAY_EXECUTABLE="$<TARGET_FILE:imhotep>")
    add_dependencies(imhotep-editor-snapshot-tests imhotep)
    add_test(NAME editor.snapshot-lifecycle COMMAND imhotep-editor-snapshot-tests)

    add_executable(imhotep-editor-snapshot-ipc-tests
        "tests/EditorSnapshotIpcTests.cpp"
        "src/editor/EditorSnapshotIpc.cpp"
    )
    target_include_directories(imhotep-editor-snapshot-ipc-tests PRIVATE include ${core_INCLUDE_DIRS})
    target_link_libraries(imhotep-editor-snapshot-ipc-tests PRIVATE imhotep_test_support yaml-cpp::yaml-cpp)
    add_test(NAME editor.snapshot-ipc COMMAND imhotep-editor-snapshot-ipc-tests)
    add_test(NAME editor.snapshot-ipc-paths COMMAND imhotep-editor-snapshot-ipc-tests "--test-case=*endpoint path*")
    # A filter that matches nothing would pass, so require the one matching case.
    set_tests_properties(editor.snapshot-ipc-paths PROPERTIES PASS_REGULAR_EXPRESSION "test cases: +1 [|] +1 passed")

    add_executable(imhotep-editor-play-tests
        "tests/EditorPlayTests.cpp"
        "src/editor/PlaySession.cpp"
        "src/editor/SceneDocument.cpp"
        "src/util/ViewLink.cpp"
        ${IMHOTEP_SCENE_ENVIRONMENT_SOURCES}
        "src/editor/SceneSession.cpp"
    )
    target_include_directories(imhotep-editor-play-tests PRIVATE include ${core_INCLUDE_DIRS})
    target_link_libraries(imhotep-editor-play-tests PRIVATE imhotep_test_support yaml-cpp::yaml-cpp)
    target_compile_definitions(imhotep-editor-play-tests PRIVATE
        IMHOTEP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    add_test(NAME editor.play-session COMMAND imhotep-editor-play-tests)

    if(NOT WIN32) # A game plays in the editor's view on macOS and Linux only.
        add_executable(imhotep-view-link-tests "tests/ViewLinkTests.cpp" "src/util/ViewLink.cpp")
        target_include_directories(imhotep-view-link-tests PRIVATE include)
        target_link_libraries(imhotep-view-link-tests PRIVATE imhotep_test_support)
        add_test(NAME editor.view-link COMMAND imhotep-view-link-tests)
    endif()

    add_executable(imhotep-editor-ui-state-tests "tests/EditorUIStateTests.cpp")
    target_link_libraries(imhotep-editor-ui-state-tests PRIVATE imhotep_test_support core)
    target_compile_definitions(imhotep-editor-ui-state-tests PRIVATE IMHOTEP_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME editor.ui-state COMMAND imhotep-editor-ui-state-tests)

    add_executable(imhotep-ui-template-tests "tests/UITemplateTests.cpp")
    target_link_libraries(imhotep-ui-template-tests PRIVATE imhotep_test_support core)
    add_test(NAME engine.ui-templates COMMAND imhotep-ui-template-tests)

    add_executable(imhotep-ui-page-tests
        "tests/UIPageTests.cpp"
        "src/editor/ColorText.cpp"
        "src/editor/CodeBox.cpp"
        "src/editor/CodeLanguage.cpp"
        "src/editor/PageCode.cpp"
        "src/editor/PageSource.cpp"
        "src/editor/SceneDocument.cpp"
        "src/editor/SettingControl.cpp"
        "src/editor/StyleText.cpp"
        "src/editor/UIPage.cpp"
    )
    target_link_libraries(imhotep-ui-page-tests PRIVATE imhotep_test_support core)
    target_compile_definitions(imhotep-ui-page-tests PRIVATE IMHOTEP_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME editor.ui-page COMMAND imhotep-ui-page-tests)

    add_executable(imhotep-editor-runtime-contract-tests
        "tests/EditorRuntimeContractTests.cpp"
        "src/editor/PlaySession.cpp"
        "src/editor/SceneDocument.cpp")
    target_link_libraries(imhotep-editor-runtime-contract-tests PRIVATE imhotep_test_support core)
    target_compile_definitions(imhotep-editor-runtime-contract-tests PRIVATE
        IMHOTEP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
        IMHOTEP_PLAY_EXECUTABLE="$<TARGET_FILE:imhotep>")
    add_dependencies(imhotep-editor-runtime-contract-tests imhotep)
    add_test(NAME editor.runtime-contract COMMAND imhotep-editor-runtime-contract-tests)
    set_tests_properties(editor.runtime-contract PROPERTIES WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" TIMEOUT 15)




    add_executable(imhotep-editor-preview-asset-tests
        "tests/EditorPreviewAssetTests.cpp"
        "src/editor/SceneDocument.cpp"
        "src/editor/SceneSession.cpp"
    )
    target_link_libraries(imhotep-editor-preview-asset-tests PRIVATE imhotep_test_support core)
    add_test(NAME editor.preview-assets COMMAND imhotep-editor-preview-asset-tests)

    # Engine smoke test: boots full engine, runs 10 frames, exits
    add_test(
        NAME engine.smoke
        COMMAND imhotep --smoke-test
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    )
    set_tests_properties(engine.smoke PROPERTIES TIMEOUT 30)

    # Engine click test: simulates START GAME button click, verifies state change
    add_test(
        NAME engine.click
        COMMAND imhotep --click-test
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    )
    set_tests_properties(engine.click PROPERTIES TIMEOUT 30)

    # Golden-image render tests (label "render"; need a display). See docs/architecture/TESTING.md.
    add_library(imhotep_image_compare STATIC "src/util/ImageCompare.cpp")
    target_include_directories(imhotep_image_compare PUBLIC include external/headers)

    add_executable(imhotep-render-compare "src/tools/RenderCompare.cpp")
    target_link_libraries(imhotep-render-compare PRIVATE imhotep_image_compare)

    add_executable(imhotep-image-compare-tests "tests/ImageCompareTests.cpp")
    target_link_libraries(imhotep-image-compare-tests PRIVATE imhotep_test_support imhotep_image_compare)
    add_test(NAME engine.image-compare COMMAND imhotep-image-compare-tests)

    # Building blocks of the MCP screenshot and timing tools.
    add_executable(imhotep-feedback-tools-tests "tests/FeedbackToolsTests.cpp")
    target_link_libraries(imhotep-feedback-tools-tests PRIVATE imhotep_test_support core imhotep_image_compare)
    add_test(NAME mcp.feedback-tools COMMAND imhotep-feedback-tools-tests)

    include(cmake/RenderTests.cmake)

    # VaporQube mid-game: seeded scenario after start, move, rotate and drop (fixed tick 4).
    imhotep_add_render_test(vaporqube-scenario
        TARGET imhotep
        ARGS --scenario-test --scenario-seed 1 --scenario-capture-dir @OUT_DIR@ --scenario-capture-tick 4
        CAPTURE_FILE scenario-seed-1-tick-4.ppm)

    # VaporQube as in vaporqube-scenario, with neon glow. That test shows that nothing changes without it.
    imhotep_add_render_test(vaporqube-glow
        TARGET imhotep
        ARGS --glow 2 --scenario-test --scenario-seed 1 --scenario-capture-dir @OUT_DIR@ --scenario-capture-tick 4
        CAPTURE_FILE scenario-seed-1-tick-4.ppm)

    # Screen effects on simple shapes, by numbers. Needs OpenGL, so it runs with the render tests.
    add_executable(imhotep-screen-effects-tests "tests/ScreenEffectsTests.cpp" "tests/GlowTests.cpp" "tests/GroundTests.cpp")
    target_link_libraries(imhotep-screen-effects-tests PRIVATE imhotep_test_support core)
    add_test(NAME render.screen-effects COMMAND imhotep-screen-effects-tests)
    set_tests_properties(render.screen-effects PROPERTIES LABELS render TIMEOUT 90 WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
    if(NOT APPLE AND NOT WIN32)
        set_tests_properties(render.screen-effects PROPERTIES
            ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe")
    endif()

    # Full screen and UI size in a window that really opens.
    add_executable(imhotep-window-mode-tests "tests/WindowModeTests.cpp")
    target_link_libraries(imhotep-window-mode-tests PRIVATE imhotep_test_support core)
    add_test(NAME render.window-mode COMMAND imhotep-window-mode-tests)
    set_tests_properties(render.window-mode PROPERTIES LABELS render TIMEOUT 90 WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
    if(NOT APPLE AND NOT WIN32)
        set_tests_properties(render.window-mode PROPERTIES
            ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe")
    endif()

    # Editor with the default test scene open and Cube1 selected.
    imhotep_add_render_test(editor-selection
        TARGET imhotep-editor
        ARGS --render-capture @OUT_DIR@/editor.ppm --render-capture-select Cube1
        CAPTURE_FILE editor.ppm)

    # A selected picture: outline along its shape, and its settings.
    imhotep_add_render_test(editor-picture
        TARGET imhotep-editor
        ARGS --scene ../res/scenes/tests/PicturesDemo.yaml --render-capture @OUT_DIR@/editor.ppm --render-capture-select Tower
        CAPTURE_FILE editor.ppm)

    # Lit shapes, turned 120 degrees: lighting that follows rotation, sun, color and smooth edges.
    imhotep_add_render_test(graphics-demo
        TARGET imhotep
        ARGS --config ../res/conf/graphics_demo.yaml --capture-frame @OUT_DIR@/demo.png --capture-frames 160
        CAPTURE_FILE demo.png)

    # Equal blocks from a fixed angle without perspective, with shadows on a floor much larger than the view.
    imhotep_add_render_test(flat-view
        TARGET imhotep
        ARGS --config ../res/conf/graphics_demo.yaml --scene scenes/tests/FlatView.yaml --capture-frame @OUT_DIR@/flat.png --capture-frames 10
        CAPTURE_FILE flat.png)

    # Pictures that cover each other and a 3D block: the figure has just walked behind the tower.
    imhotep_add_render_test(pictures-demo
        TARGET imhotep
        ARGS --config ../res/conf/pictures_demo.yaml --capture-frame @OUT_DIR@/pictures.png --capture-frames 102
        CAPTURE_FILE pictures.png)

    # A lamp for each shape: every object shows its own light, although alike ones are drawn in one call.
    imhotep_add_render_test(many-lights
        TARGET imhotep
        ARGS --config ../res/conf/many_lights.yaml --capture-frame @OUT_DIR@/lights.png --capture-frames 80
        CAPTURE_FILE lights.png)

    # A game that has its own folder: its model and its shader, which includes the engine's files.
    imhotep_add_render_test(game-folder
        TARGET imhotep
        ARGS --game ../examples/game-folder --capture-frame @OUT_DIR@/game.png --capture-frames 40
        CAPTURE_FILE game.png)

    # A game whose content comes from its data tables.
    imhotep_add_render_test(data-tables
        TARGET imhotep
        ARGS --game ../examples/data-tables --capture-frame @OUT_DIR@/tables.png --capture-frames 40
        CAPTURE_FILE tables.png)

    # VaporQube's ground and sky with the "peaks" terrain. The default "folds" are in vaporqube-scenario.
    imhotep_add_render_test(terrain-peaks
        TARGET imhotep
        ARGS --config ../res/conf/terrain_demo.yaml --capture-frame @OUT_DIR@/terrain.png --capture-frames 30
        CAPTURE_FILE terrain.png)

    # The machines of the grid simulation, shown with cubes.
    if(IMHOTEP_BUILD_GRIDSIM)
        imhotep_add_render_test(grid-demo
            TARGET imhotep
            ARGS --config ../res/conf/grid_demo.yaml --capture-frame @OUT_DIR@/demo.png --capture-frames 240
            CAPTURE_FILE demo.png)

        # The same demo played with test keys and a test mouse.
        add_executable(imhotep-grid-demo-tests "tests/GridDemoTests.cpp")
        target_link_libraries(imhotep-grid-demo-tests PRIVATE imhotep_test_support core imhotep_gridsim_lua)
        add_test(NAME render.grid-demo-controls COMMAND imhotep-grid-demo-tests)
        set_tests_properties(render.grid-demo-controls PROPERTIES
            LABELS render TIMEOUT 60 WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
        if(NOT APPLE AND NOT WIN32)
            set_tests_properties(render.grid-demo-controls PROPERTIES
                ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe")
        endif()
    endif()

    # The presets Neon glow and Old TV, on a scene that is only shapes. Game and editor.
    imhotep_add_render_test(effects-demo
        TARGET imhotep
        ARGS --config ../res/conf/effects_demo.yaml --capture-frame @OUT_DIR@/demo.png --capture-frames 60
        CAPTURE_FILE demo.png)
    imhotep_add_render_test(editor-effects
        TARGET imhotep-editor
        ARGS --scene ../res/scenes/tests/EffectsDemo.yaml --render-capture @OUT_DIR@/editor.ppm --render-capture-tab effects
        CAPTURE_FILE editor.ppm)
    imhotep_add_render_test(editor-code
        TARGET imhotep-editor
        ARGS --scene ../res/scenes/tests/EffectsDemo.yaml --render-capture @OUT_DIR@/editor.ppm --render-capture-tab code
        CAPTURE_FILE editor.ppm)

    # An example's data table with pictures in it, and the fields of its first row.
    imhotep_add_render_test(editor-tables
        TARGET imhotep-editor
        ARGS --game ../examples/data-tables --render-capture @OUT_DIR@/editor.ppm --render-capture-tab tables --render-capture-select things
        CAPTURE_FILE editor.ppm)

    # VaporQube's page with its code, values and screens. The scene that is open is another one, so none shows behind it.
    imhotep_add_render_test(editor-ui
        TARGET imhotep-editor
        ARGS --render-capture @OUT_DIR@/editor.ppm --render-capture-tab ui
        CAPTURE_FILE editor.ppm)

    # Play runs with a log (--play). Draws nothing, but loading needs OpenGL, so it runs with the render tests.
    if(Python3_Interpreter_FOUND)
        add_test(NAME render.play-runs
            COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/PlayRunTests.py"
                "$<TARGET_FILE:imhotep>" "${CMAKE_BINARY_DIR}")
        set_tests_properties(render.play-runs PROPERTIES LABELS render TIMEOUT 120)
        if(NOT APPLE AND NOT WIN32)
            set_tests_properties(render.play-runs PROPERTIES
                ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe")
        endif()
    endif()

    # The same editor as on a Retina/HiDPI display: an 800x450 window with 2 pixels per unit.
    imhotep_add_render_test(editor-hidpi
        TARGET imhotep-editor
        ARGS --render-capture @OUT_DIR@/editor.ppm --render-capture-select Cube1 --simulate-pixel-ratio 2
        CAPTURE_FILE editor.ppm)

    # The editor in a real window, driven with test mouse and keyboard input. Compares state, not pixels.
    add_executable(imhotep-editor-window-tests "tests/EditorWindowTests.cpp" ${IMHOTEP_EDITOR_SOURCES})
    target_include_directories(imhotep-editor-window-tests PRIVATE ${core_INCLUDE_DIRS})
    target_link_libraries(imhotep-editor-window-tests PRIVATE imhotep_test_support core)
    target_compile_definitions(imhotep-editor-window-tests PRIVATE
        IMHOTEP_PLAY_EXECUTABLE="$<TARGET_FILE:imhotep>")
    add_dependencies(imhotep-editor-window-tests imhotep)
    # In parts, so that they can run side by side.
    add_test(NAME render.editor-window COMMAND imhotep-editor-window-tests "--test-suite-exclude=shader panel,UI pages,play,data tables")
    add_test(NAME render.editor-shader-panel COMMAND imhotep-editor-window-tests "--test-suite=shader panel")
    add_test(NAME render.editor-ui-pages COMMAND imhotep-editor-window-tests "--test-suite=UI pages")
    add_test(NAME render.editor-play COMMAND imhotep-editor-window-tests "--test-suite=play")
    add_test(NAME render.editor-data-tables COMMAND imhotep-editor-window-tests "--test-suite=data tables")
    set_tests_properties(render.editor-window render.editor-shader-panel render.editor-ui-pages render.editor-play render.editor-data-tables PROPERTIES
        LABELS render TIMEOUT 300 WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
    # The shader panel's tests keep an effect of their own in res/ for a moment. Tests that read the whole folder wait.
    set_tests_properties(render.editor-shader-panel editor.script-preview editor.scene-document PROPERTIES
        RESOURCE_LOCK effects-folder)
    if(NOT APPLE AND NOT WIN32)
        set_tests_properties(render.editor-window render.editor-shader-panel render.editor-ui-pages render.editor-play render.editor-data-tables PROPERTIES
            ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe")
    endif()

    # MCP feedback tools end to end: game --capture-frame, and live Editor screenshots and timings
    # over its socket. Checks shapes, not pixels, so it needs no reference images.
    if(NOT WIN32)
        add_test(NAME render.feedback-tools-live
            COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/tests/FeedbackCaptureLiveTests.py"
                "$<TARGET_FILE:imhotep>" "$<TARGET_FILE:imhotep-editor>" "${CMAKE_BINARY_DIR}")
        set_tests_properties(render.feedback-tools-live PROPERTIES LABELS render TIMEOUT 180)
        if(NOT APPLE)
            set_tests_properties(render.feedback-tools-live PROPERTIES
                ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe")
        endif()
    endif()
endif()

# ============================================================================
# Installation Configuration (for distributable builds)
# ============================================================================
# CMake install() commands define where files go when running:
#   cmake --install . --prefix /path/to/install
#
# For macOS app bundles, the structure is:
#   Imhotep.app/Contents/MacOS/imhotep      (executable)
#   Imhotep.app/Contents/Frameworks/        (dylibs)
#   Imhotep.app/Contents/Resources/         (assets, bundled Python)

# --- macOS App Bundle Properties ---
# Only enable bundle mode when building for distribution (not during development)
option(IMHOTEP_BUILD_BUNDLE "Build macOS app bundle (for distribution)" OFF)

if(APPLE AND IMHOTEP_BUILD_BUNDLE)
    set_target_properties(imhotep PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "${IMHOTEP_GAME_NAME}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        # INSTALL_RPATH tells the executable where to find dylibs at runtime
        # @executable_path = directory containing the executable
        INSTALL_RPATH "@executable_path/../Frameworks"
        BUILD_WITH_INSTALL_RPATH TRUE
    )

    set_target_properties(core PROPERTIES
        INSTALL_RPATH "@loader_path"
        BUILD_WITH_INSTALL_RPATH TRUE
    )

    # Engine Python module needs rpath for finding core library
    if(IMHOTEP_ENABLE_PYTHON)
        set_target_properties(engine PROPERTIES
            INSTALL_RPATH "@loader_path"
            BUILD_WITH_INSTALL_RPATH TRUE
        )
    endif()
endif()

# Linux RPATH
if(NOT APPLE AND NOT WIN32)
    set_target_properties(imhotep PROPERTIES INSTALL_RPATH "$ORIGIN" BUILD_WITH_INSTALL_RPATH TRUE)
    set_target_properties(core PROPERTIES INSTALL_RPATH "$ORIGIN" BUILD_WITH_INSTALL_RPATH TRUE)
endif()

# --- Install Targets ---
if(APPLE AND IMHOTEP_BUILD_BUNDLE)
    # macOS .app bundle layout
    install(TARGETS imhotep
        BUNDLE DESTINATION .
    )

    install(TARGETS core
        LIBRARY DESTINATION ${IMHOTEP_GAME_NAME}.app/Contents/Frameworks
    )

    if(IMHOTEP_ENABLE_PYTHON)
        install(TARGETS engine
            LIBRARY DESTINATION ${IMHOTEP_GAME_NAME}.app/Contents/Frameworks
        )
    endif()

    install(DIRECTORY ${CMAKE_SOURCE_DIR}/res/
        DESTINATION ${IMHOTEP_GAME_NAME}.app/Contents/Resources/res
        PATTERN ".DS_Store" EXCLUDE
        PATTERN "__pycache__" EXCLUDE
    )
else()
    # Windows/Linux flat directory layout
    install(TARGETS imhotep
        RUNTIME DESTINATION ${IMHOTEP_GAME_NAME}
    )

    install(TARGETS core
        LIBRARY DESTINATION ${IMHOTEP_GAME_NAME}
        RUNTIME DESTINATION ${IMHOTEP_GAME_NAME}
    )

    if(IMHOTEP_ENABLE_PYTHON)
        install(TARGETS engine
            LIBRARY DESTINATION ${IMHOTEP_GAME_NAME}
            RUNTIME DESTINATION ${IMHOTEP_GAME_NAME}
        )
    endif()

    install(DIRECTORY ${CMAKE_SOURCE_DIR}/res/
        DESTINATION ${IMHOTEP_GAME_NAME}/res
        PATTERN ".DS_Store" EXCLUDE
        PATTERN "__pycache__" EXCLUDE
    )
endif()

# --- Optional: Bundled Python ---
option(IMHOTEP_BUNDLE_PYTHON "Bundle Python runtime for distribution" OFF)
set(IMHOTEP_PYTHON_BUNDLE_PATH "" CACHE PATH "Path to portable Python installation")

if(IMHOTEP_ENABLE_PYTHON AND IMHOTEP_BUNDLE_PYTHON AND EXISTS "${IMHOTEP_PYTHON_BUNDLE_PATH}")
    message(STATUS "Bundling Python from: ${IMHOTEP_PYTHON_BUNDLE_PATH}")
    if(APPLE AND IMHOTEP_BUILD_BUNDLE)
        install(DIRECTORY ${IMHOTEP_PYTHON_BUNDLE_PATH}/
            DESTINATION ${IMHOTEP_GAME_NAME}.app/Contents/Resources/python
            PATTERN "__pycache__" EXCLUDE
            PATTERN "*.pyc" EXCLUDE
            PATTERN "test" EXCLUDE
            PATTERN "tests" EXCLUDE
            PATTERN "pip*" EXCLUDE
        )
    else()
        install(DIRECTORY ${IMHOTEP_PYTHON_BUNDLE_PATH}/
            DESTINATION ${IMHOTEP_GAME_NAME}/python
            PATTERN "__pycache__" EXCLUDE
            PATTERN "*.pyc" EXCLUDE
            PATTERN "test" EXCLUDE
            PATTERN "tests" EXCLUDE
            PATTERN "pip*" EXCLUDE
        )
    endif()
endif()
