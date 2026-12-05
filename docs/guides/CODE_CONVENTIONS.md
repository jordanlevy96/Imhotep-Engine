# Code Conventions

Formatting: 4-space indent, Allman braces.

---

## Naming Conventions

| Kind | Style | Examples |
|------|-------|---------|
| Classes / Types | PascalCase | `HTMLRendererMT`, `ReactiveUI`, `WindowManager` |
| Files | Match class name | `HTMLRendererMT.h`, `HTMLRendererMT.cpp` |
| Methods / Functions | PascalCase | `Initialize()`, `LoadHTML()`, `GetInstance()` |
| Member variables | `m_` prefix | `m_frontBuffer`, `m_texture`, `m_width` |
| Parameters / locals | camelCase | `width`, `height`, `needsRender` |

**Meaningful suffixes**:

- `-MT` = Multi-Threaded (`HTMLRendererMT`)
- `-Manager` = Singleton controller (`WindowManager`, `ScriptManager`)
- `-System` = ECS system (`RenderSystem`, `TweenSystem`, `ScriptSystem`)

---

## Doxygen Comment Style

All public headers use Doxygen comments for IDE integration (VS Code, CLion, Visual Studio).

**Class / function format**:

```cpp
/**
 * @brief One-line description
 *
 * Detailed explanation if needed.
 *
 * @param paramName Parameter description
 * @return Return value description
 * @note Thread safety, performance, or other important notes
 * @see Related doc or code reference
 */
```

**Member variable format**:

```cpp
int m_width = 800;  ///< Short description after declaration
```

**Required for**: all public API classes and functions, complex internal functions, thread-safety-critical code.

**Examples to follow**: `include/util/Logger.h`, `include/Camera.h`, `include/systems/HTMLRendererMT.h`

---

## Comments and API contracts

Prefer clear names and types over comments that repeat a method name or describe ordinary control flow. Add a brief comment when it explains a contract callers cannot infer from the signature or implementation, such as ownership, thread affinity, units, path roots, failure guarantees, or a non-obvious invariant.

Use Doxygen for public contracts when useful. Keep file headers to a short `@file` description; omit line counts and function indexes, which drift as code changes.

---

## Logging

[Quill](https://github.com/odygrd/quill) v11.0.2, asynchronous. Include `util/Logger.h`:

```cpp
LOG_TRACE_L1("[HTMLRendererMT] LoadHTML called ({} bytes)", html.size());
LOG_DEBUG / LOG_INFO / LOG_WARNING / LOG_ERROR / LOG_CRITICAL(...)
```

Output goes to the console and to a file named by the config's `logPath` (`vaporqube.log`, `editor.log`) in `PathResolver::GetLogPath()`: `logs/` at the repository root in development, `~/Library/Logs/<AppName>/` in a macOS bundle, or `logs/` beside the executable in a Linux/Windows install. `EngineCore` initializes the logger; both `main()`s call `Logger::Shutdown()` on every exit path to flush it.

**Level**, highest precedence first: `--log-level <level>` (game and editor), the `IMHOTEP_LOG_LEVEL` environment variable, then the `IMHOTEP_LOG_LEVEL` CMake default (`Info`). Levels are case-insensitive: `trace_l3`, `trace_l2`, `trace_l1`, `debug`, `info`, `warning`, `error`, `critical`, `off` (`TraceL3` style also works). An unknown flag value exits with usage (code 2); an unknown environment value logs a warning.

**Crashes**: `CrashHandler::Install()`, called first in both `main()`s, catches SIGSEGV/SIGBUS/SIGILL/SIGFPE/SIGABRT (macOS/Linux), unhandled SEH exceptions (Windows), and uncaught C++ exceptions. It prints a stack trace to stderr, writes it to the log, flushes the log, then re-raises so exit codes and core dumps are unchanged. Frames without a name show `module+offset`; resolve them with `addr2line -C -f -e <module> <offset>` (Linux) or `atos` (macOS).

---

## Versioning

Format: `MAJOR.MINOR.PATCH` (Semantic Versioning 2.0.0)

**Source of truth**: the `project(imhotep VERSION X.Y.Z)` declaration in `CMakeLists.txt`

**To update version**:
1. Edit `project(imhotep VERSION X.Y.Z)` in `CMakeLists.txt`
2. Run `cmake ..` to regenerate `include/util/Version.h`
3. Add entry to `CHANGELOG.md`
4. Update any user-facing version references that actually exist (currently the `CLAUDE.md` header)

**Usage in code**:

```cpp
#include "util/Version.h"
LOG_INFO("Running {}", imhotep::Version::GetBanner());  // "Imhotep Engine v0.1.0"
```
