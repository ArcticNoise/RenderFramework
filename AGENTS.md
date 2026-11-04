# RenderFramework — agent instructions

Cross-platform 2D render framework in C++20. Static libraries. Not domain code: the framework only.

## Sources of truth

Do not copy the same fact into several files. Update the file that owns it.

| What | Where |
|------|--------|
| Architecture, API contracts, determinism, backend, limits | `docs/design.md` |
| Implementation order, TDD tasks | `PLAN.md` |
| How an agent works in this repo | this file |
| How to build, test, and call the libraries | `README.md` |
| How to use the public headers | skill `render-framework` |

Until `PLAN.md` is done, implement only from it. Do not invent a parallel architecture. Divergence from `docs/design.md` is forbidden. If the plan and the design conflict, fix the plan; do not silently change the design. If the contract itself is wrong, edit `docs/design.md` first and say so.

## Hard rules

1. **TDD.** A failing Google Test first, then the minimum code, then refactor. Do not write the module and add tests afterwards.
2. **Production has no third-party libraries.** STL only in `src/` and `include/`. No Boost, EASTL, EnTT, flecs, spdlog, or fmt. Win32, WGL, X11, GLX, and OpenGL headers are allowed only under `src/gl/` (`Rendering.Backend.OpenGL`). ECSFramework stays a git submodule at `third_party/ECSFramework` and is included as `<ecs/...>`. Do not copy it into `src/` or `include/`.
3. **Google Test only in `tests/`.** CMake FetchContent, pinned version, not installed with the libraries.
4. **Public API = `include/rf/**`.** Consumers do not see `src/` or `rf::detail`. Do not put `src/` on the interface.
5. **Determinism.** See the contract in `docs/design.md`. Forbidden in Core and in extraction: `rand`, wall-clock, `std::chrono`, `std::unordered_*` for iteration / id / schedule order, `typeid` as type identity, pointer addresses as order, static-init registration as the only path, and parallel floating-point reductions. The render oracle is `command_hash`. ECSFramework's `World::state_hash()` is a different oracle. Do not feed command bytes through it.
6. **No exceptions and no required RTTI** in the libraries. Virtual functions on the backend seam are allowed. Do not use `typeid` or `dynamic_cast`.
7. **Where `Rendering.ECS` uses ECSFramework, v1 components are trivially copyable and trivially destructible.** Otherwise `static_assert` at registration.
8. **Archetypes + SoA chunks stay in ECSFramework.** This repo does not invent a second component store.
9. **Render systems register in `EPhase::Late`.** Phases are fixed: Early → Update → Late. The ECS framework resolves `DependsOn`. A cycle is `EStatus::CycleDetected` and a path `"A -> B -> C -> A"`.
10. **Do not patch either library from the outside.** No `#define` before an include that changes a header. No public using-declaration of a detail type.
11. **No `friend class` / `friend` on types.** Boundaries are explicit interfaces. Comparison operators are members, not friends. No exceptions.
12. **Do not commit if unit tests are red or did not run.** The checks in this file duplicate the pre-commit hook; they do not replace it. The agent runs the tests **before** `git commit`. `git commit --no-verify` and `git commit --no-gpg-sign` to skip the hook are forbidden. Exception: there is no root `CMakeLists.txt` yet (the hook skips the test run). There is no CI. Do not force-push `main`.
13. **After every C++ edit, run clang-format** (`clang-format -i --style=file <path>`). Style comes only from the root `.clang-format`. The hook checks **staged** content (`--dry-run --Werror`) and rejects the commit on a mismatch. If clang-format is not available, a C++ commit is rejected too.
14. **Comments and docs are English.** A comment stays only when it explains a non-obvious why or constraint. If the name or the logic already says what the code does, delete the comment. `README.md` and `docs/` do not mention engines or consumers.
15. **One public type per header.** Every public class, struct, enum, tag, and distinct type alias has its own header. Do not put two or three public types in one file. Private helpers under `src/` may stay grouped.
16. **Header name matches the type.** `Version` is `version.hpp`. `EStatus` is `EStatus.hpp`. The umbrella is `include/rf/rf.hpp`. Macros stay in `include/rf/macros.hpp`.
17. **Enumerations start with `E`.** Public and private enums use that prefix.
18. **Forward-declare.** A header includes another header only when it needs a complete type. When a declaration is enough, forward-declare and include from the `.cpp`.
19. **Allman braces.** `.clang-format` sets `BreakBeforeBraces: Allman`. Short functions, lambdas, blocks, `if`s, and loops keep the brace on the next line (`AllowShortFunctionsOnASingleLine: None`, `AllowShortLambdasOnASingleLine: None`, `AllowShortBlocksOnASingleLine: Never`, `AllowShortIfStatementsOnASingleLine: Never`, `AllowShortLoopsOnASingleLine: false`). Format C++ only. Do not run clang-format on Markdown.
20. **Namespace indentation.** Every nesting level inside a namespace is indented one level. `.clang-format` sets `NamespaceIndentation: All`. Leave `IndentWidth` at 4 and `UseTab` at `Never`. A further nested namespace block is indented another level. `namespace rf::core` is one namespace definition, so its body is indented once.
21. **Anonymous namespaces at file scope.** In a `.cpp` file an anonymous namespace is at file scope. Never nest one inside a named namespace. Qualify names that the move hides. A using-declaration inside the anonymous namespace is acceptable when it is clearly simpler. Internal linkage stays.
22. **No redundant blank lines.** No blank line immediately after `{` or immediately before `}`. Never two consecutive blank lines. `.clang-format` sets `KeepEmptyLinesAtTheStartOfBlocks: false` and `MaxEmptyLinesToKeep: 1`. clang-format still keeps a blank after a namespace `{` and before a namespace `}`; do not leave those.
23. **Blank lines around control blocks.** One blank line before and after each `if` / `else` chain, `for`, `while`, `do`, and `switch`. No blank before when the block directly follows `{`. No blank after when it is directly followed by `}`. `else` and `else if` belong to the same block, with no blank between them. Comment-only lines immediately above the block stay with it. clang-format cannot express this. `tools/check_style.py` enforces rules 21–23 (Python stdlib only). The pre-commit hook runs it on staged C++ next to clang-format.
24. **The skill matches the headers.** `.grok/skills/render-framework/SKILL.md` changes in the same pull request as any public API or behavior change.

## Determinism contract

This is a hard requirement for Core and for extraction. The byte layout is in `docs/design.md`.

- The same `RenderScene`, and the same ECS `World` contents, produce the same command stream, the same sort keys, the same batches, and the same `command_hash`, at thread count 1 and at any larger count the caller passes. Allocation addresses, `unordered_*` iteration, and timing do not change that.
- Sorts are stable over a key that already breaks every tie. The general path is `std::stable_sort`. A stable counting sort may replace it when the order is the same.
- `command_hash` runs on the calling thread after the stream is complete. It is FNV-1a 64 over canonical bytes. It is not `World::state_hash()`.
- `World::state_hash()` is the ECS oracle: same API sequence, same registered names, same `WorldConfig` except `thread_count`, same `dt` sequence, bit-identical. Compare 1 thread vs N. Not sleep. Not "approximately equal".
- Do not compile the libraries with `-ffast-math` or `/fp:fast`.
- GPU pixels are not the determinism check. A golden image may use a tolerance.

## Stack

- C++20. MSVC 2022: `/permissive-`, `/W4 /WX` on our code, plus `/fp:precise`. Exceptions and RTTI are off (`/EHs-c-`, `/GR-`). Other compilers: `-Wall -Wextra -Wpedantic -Werror -fno-exceptions -fno-rtti -fno-fast-math` on our code.
- CMake ≥ 3.24. Multi-config (Visual Studio) and single-config (Ninja, Unix Makefiles) both work.
- Default artifacts: static libraries `Rendering.Core`, `Rendering.ECS`, `Rendering.Backend.OpenGL`.
- Tests: Google Test. The hook builds the `rf_tests` target, which depends on `rf_core_tests`, `rf_ecs_tests`, and `rf_gl_tests`.
- ECSFramework: `add_subdirectory(third_party/ECSFramework)`, link `ECSFramework::ECSFramework`. Static is that project's default (`ECS_BUILD_SHARED` off).

## Layout

```
include/rf/          public headers (the only public include root)
src/core/            Rendering.Core
src/ecs/             Rendering.ECS
src/gl/              Rendering.Backend.OpenGL, including Win32/X11/GL
tests/               Google Test
tools/githooks/      versioned git hooks (core.hooksPath)
third_party/ECSFramework/   gitlink, not vendored sources
docs/design.md       spec
PLAN.md              plan
```

Names: namespace `rf` (`rf::core`, `rf::ecs`, `rf::gl`, `rf::platform`); types `PascalCase`; functions and methods `snake_case`; variable templates `snake_case` ending in `_v`. Public type headers match the type. Umbrella `rf/rf.hpp`. Macros in `rf/macros.hpp`, and only `RF_*`. Enumerations start with `E`. `const` is on the left. Pointers and references match `.clang-format` (`PointerAlignment: Left`, `ReferenceAlignment: Pointer`). Whitespace, Allman braces, namespace indentation (`NamespaceIndentation: All`), and includes belong to `.clang-format`. Every nesting level inside a namespace is indented one level. Anonymous namespaces, redundant blank lines, and blank lines around control blocks belong to `tools/check_style.py` (rules 21–23).

```cpp
namespace rf::core
{
    struct ModuleInfo
    {
    };
}
```

`rf::platform` is a namespace inside `Rendering.Backend.OpenGL`, not a fourth CMake target. It moves to its own target only when a second backend needs the same window code.

| CMake target | Namespace | May include |
| --- | --- | --- |
| `Rendering.Core` | `rf`, `rf::core` | `<rf/...>`, system C++ headers |
| `Rendering.ECS` | `rf::ecs` | Core, `<ecs/...>`, system C++ headers |
| `Rendering.Backend.OpenGL` | `rf::gl`, `rf::platform` | Core, `src/gl/**`, Win32/WGL or X11/GLX, OpenGL |

Core does not include OpenGL or `<ecs/...>`. The ECS module does not include OpenGL. The backend does not include `<ecs/...>`.

## Commands

From the repo root.

Visual Studio 2022:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Clang or gcc, single-config (repeat with `Release`):

```bash
cmake -S . -B build/debug -G "Unix Makefiles" \
  -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug
ctest --test-dir build/debug --output-on-failure
```

Pass `clang` and `clang++` for the clang build. Both configurations are required before a pull request.

Git hooks (required in this clone; the first top-level configure sets this):

```powershell
git config core.hooksPath tools/githooks
```

`tools/install_hooks.sh` does the same. `pre-commit`, in order:

1. clang-format `--dry-run --Werror` on staged `*.h` / `*.hpp` / `*.cpp` / … (when any are staged).
2. `tools/check_style.py` on the same staged C++ (anonymous namespaces, blank lines, control-block spacing).
3. Build `rf_tests` (Debug) and CTest — only once `CMakeLists.txt` exists. Visual Studio when that generator is available; otherwise Ninja or Unix Makefiles with `CMAKE_BUILD_TYPE=Debug`. The build directory is `RF_BUILD_DIR` or `build`.

Red tests, unformatted C++, style-checker violations, an empty test list, a broken build, or missing clang-format or Python with staged C++: exit ≠ 0, no commit.

Format one file after an edit:

```powershell
clang-format -i --style=file path\to\file.cpp
```

If `clang-format` is not on `PATH` on Windows: `& "${env:ProgramFiles}\LLVM\bin\clang-format.exe" -i --style=file path\to\file.cpp`.

Check one file (Windows: `python`):

```powershell
python tools/check_style.py path\to\file.cpp
python tools/check_style.py --fix path\to\file.cpp
```

`--fix` rewrites rules 22 and 23. It does not move an anonymous namespace.

## Workflow

- One task from `PLAN.md` at a time. Do not check the task box until that task's tests are green.
- After each C++ edit, `clang-format -i --style=file` on that file, then `python3 tools/check_style.py` on it, before moving on.
- Commit **only** after clang-format is clean, the style checker is clean, and the tests passed. The hook checks this. Do not bypass it.
- Commit subjects: `feat:` / `test:` / `fix:` / `docs:` / `build:`. Do not mix unrelated tasks in one commit.
- A new public symbol gets a test immediately, and a line in `docs/design.md` when it is a contract.
- Required edges: 0, 1, many, max, empty world, full capacity, stale entity, empty query, dependency cycle, 1 thread vs N threads (`command_hash` matches, and `World::state_hash()` matches when the world is what changed).
- Do not add phases beyond Early / Update / Late. Do not add non-trivial ECS components. Do not add a third-party library "for now".
- `command_hash` and the 1-vs-N thread comparison are the render parallelism oracle. `state_hash()` is the ECS one. Not sleep, and not "approximately equal".

## System registration

Rendering systems use the ECS explicit API. Tests do too:

```cpp
world.register_component<SpriteRenderer>();
world.register_system<ExtractSprites>();
world.build();
world.update(dt);
```

`ExtractSprites` is `EPhase::Late`. `Reads` / `Writes` / `Excludes` declare query access. `DependsOn<>` is a nested using, not a call order. Gameplay writes belong in Update. Late runs after Update.

## Do not

- Do not make the framework header-only.
- Do not make a DLL the only way to ship.
- Do not iterate `unordered` containers, and do not use a pointer address as an order.
- Do not read `std::chrono` inside `update`, extraction, or `build_commands`. `dt` comes from the caller. A benchmark may time the call from outside.
- Do not leave a public template that requires an include of `src/`.
- Do not include Win32, X11, or OpenGL outside `src/gl/`.
- Do not add domain components (health, inventory, …) to this repository — test fixtures only. A sprite, a material, a camera, and a light are framework data.
- Do not commit with red tests or unformatted C++, and do not bypass `tools/githooks/pre-commit`.
- Do not merge with conflicts, reverts, or hacks. Do not force-push `main`.

## When to edit this file

Only when the **agent workflow** changes: build commands, bans, directory layout, the TDD ritual. Do not copy API signatures here — they live in `docs/design.md`.
