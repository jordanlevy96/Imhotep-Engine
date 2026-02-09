# References and acknowledgements

## Dependencies

| Library | Use | License | Source |
|---|---|---|---|
| [GLFW](https://www.glfw.org/) 3.4 | Windows, input, OpenGL context | Zlib | CMake `FetchContent` |
| [GLAD](https://glad.dav1d.de/) | OpenGL loader | MIT (generated) | Vendored |
| [GLM](https://github.com/g-truc/glm) | Vector, matrix, quaternion math | MIT | Submodule |
| [FreeType](https://freetype.org/) | Font loading and glyph rasterization | FreeType (BSD-style) | System package |
| [litehtml](https://github.com/litehtml/litehtml) | HTML/CSS parsing and layout for the UI | BSD 3-Clause | Submodule |
| [Lua](https://www.lua.org/) | Game logic and UI state | MIT | Submodule (lua-cmake) |
| [sol2](https://github.com/ThePhD/sol2) | C++17 Lua bindings | MIT | Submodule |
| [Python](https://www.python.org/) + [pybind11](https://github.com/pybind/pybind11) | Optional embedded Python, scene session module | PSF / BSD 3-Clause | System package / submodule |
| [python-build-standalone](https://github.com/indygreg/python-build-standalone) | Portable Python for macOS bundles (`scripts/export.sh`) | 0BSD | Downloaded at packaging |
| [yaml-cpp](https://github.com/jbeder/yaml-cpp) | Config and scene YAML | MIT | Submodule |
| [Quill](https://github.com/odygrd/quill) 11.0.2 | Asynchronous logging | MIT | CMake `FetchContent` |
| [doctest](https://github.com/doctest/doctest) 2.5.3 | C++ tests (`tests/`, not shipped) | MIT | CMake `FetchContent` |
| [stb_image, stb_image_write](https://github.com/nothings/stb) | Image loading (textures, splash, UI images), scenario JPEG capture | MIT or public domain | Vendored (`external/headers/`) |
| [tinyobjloader](https://github.com/tinyobjloader/tinyobjloader) | OBJ mesh loading | MIT | Vendored (`external/headers/`) |
| [miniaudio](https://github.com/mackron/miniaudio) 0.11.24 | Music and sound effects | MIT-0 or public domain | Vendored (`external/headers/`) |
| [MCP Python SDK](https://github.com/modelcontextprotocol/python-sdk) | Local MCP server (`tools/mcp/`) | MIT | `tools/mcp/uv.lock` |

See each project for full license text. Build tooling: [CMake](https://cmake.org/), [uv](https://github.com/astral-sh/uv), and [Homebrew](https://brew.sh/) on macOS.

## Learning resources

- [Khronos PBR Neutral tone mapper](https://github.com/KhronosGroup/ToneMapping/tree/main/PBR_Neutral) — the highlight curve in `res/shaders/include/Lighting.glsl`
- [LearnOpenGL](https://learnopengl.com/) — rendering, cameras, lighting, shaders
- [Game Programming Patterns](https://gameprogrammingpatterns.com/) — ECS, game loop, optimization patterns
- [The Cherno](https://www.youtube.com/@TheCherno) — C++, OpenGL, engine architecture
- [docs.gl](https://docs.gl/), [cppreference.com](https://cppreference.com/), Stack Overflow

## Inspiration

- [Vue.js](https://vuejs.org/) — template directives, interpolation, and reactive state
- [Paradox Interactive](https://www.paradoxinteractive.com/) games (Crusader Kings III, Europa Universalis V, Victoria 3) — target UI complexity and data-driven, moddable UI

## Platforms

Developed and tested on macOS (Apple Silicon and Intel, Clang) and Ubuntu/Debian (GCC); Windows (MSVC) has limited testing. CI runs on Ubuntu 24.04.

## AI-assisted development

Portions of this project were developed with [Claude Code](https://claude.com/claude-code) (Anthropic), including architecture and documentation, logging integration, CMake fixes, and refactoring. The maintainer reviewed, tested, and integrated all AI-assisted code.
