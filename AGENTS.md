# RenderFramework agent rules

RenderFramework is a cross-platform 2D render framework. Public headers live under `include/rf/`. Namespaces are `rf`, `rf::core`, `rf::ecs`, `rf::gl`, and `rf::platform`. Static libraries are `Rendering.Core`, `Rendering.ECS`, and `Rendering.Backend.OpenGL`.

`docs/design.md` is the architecture source of truth. `PLAN.md` is the task order. This file is the process. `README.md` is build and use. `.grok/skills/render-framework/SKILL.md` is the public API and must match the headers.

## Rules

1. C++20, framework only, no domain code. Domain components appear only as test fixtures. A sprite, a material, a camera, and a light are framework data. Gameplay components are not.
2. Single sources of truth: `docs/design.md` (architecture and contracts), `PLAN.md` (task order), `AGENTS.md` (process), `README.md` (build and use), the skill (public API).
3. No deviation from `docs/design.md`. Change the design first and say so in the pull request.
4. No third-party libraries in `src/` or `include/`. The C++ standard library is allowed. Win32, WGL, X11, GLX, and OpenGL headers are allowed only inside `Rendering.Backend.OpenGL`, which means only under `src/gl/`. `tools/check_style.py` rejects those includes anywhere else. GoogleTest is allowed only in `tests/`, fetched by CMake `FetchContent` at a pinned URL, and is not installed. ECSFramework stays a git submodule at `third_party/ECSFramework` and is included as `<ecs/...>`.
5. Public API only under `include/rf/**`. `src/` and any detail headers are not part of the public API.
6. No exceptions. No required RTTI. Do not throw, and do not use `typeid` or `dynamic_cast`. Virtual functions on the backend seam are allowed. RTTI is not required for them.
7. No `friend`. Comparison operators are members.
8. Determinism is a hard contract for Core and for ECS extraction. The same `RenderScene`, and the same ECSFramework `World` contents, produce the same command stream, the same sort keys, the same batches, and the same `command_hash`, for any thread count. The hash does not depend on allocation addresses, `unordered_*` iteration, pointer ordering, or timing. Sorts are `std::stable_sort` over a key that already breaks every tie. Core does not use parallel floating-point reductions. GPU pixel output is not required to be bit-exact. The byte layout and the 1-vs-N test are specified in `docs/design.md` and planned in `PLAN.md`. Also forbidden in Core and in extraction: `rand`, the system clock, `std::chrono`, `typeid` as a type id, and static constructors as the only registration path.
9. Where `Rendering.ECS` uses ECSFramework, v1 components are trivially copyable and trivially destructible, with a `static_assert` at registration.
10. Where `Rendering.ECS` uses ECSFramework, component storage is the archetype SoA chunks ECSFramework already provides. This repo does not invent a second store.
11. Where `Rendering.ECS` uses ECSFramework, phases are Early, Update, and Late. Dependencies use `DependsOn<>`. A cycle returns `EStatus::CycleDetected` and the path. Render systems register in Late.
12. No external patching. No `#define` before an include to change a header. No public `using` of a detail type.
13. Not header-only. A DLL is not the only delivery. Static libraries are the default.
14. No `std::chrono` inside update, extraction, or `build_commands`. The caller passes `dt`. A benchmark may time the call from outside the library.
15. One public type per header. The file is named after the type. `include/rf/rf.hpp` is the umbrella. Macros live in `include/rf/macros.hpp` and use the `RF_` prefix.
16. Enum names start with `E`, including private enums.
17. Types are PascalCase. Functions and methods are snake_case. Variable templates are snake_case and end in `_v`. Everything is in the `rf` namespace tree.
18. Prefer forward declarations.
19. Allman braces. Nothing short stays on one line: functions, lambdas, `if`, loops, enums, and `case` labels.
20. 4 spaces. No tabs. Column limit 100.
21. `NamespaceIndentation: All`.
22. `int* p`, `int& r`. `const` is on the left.
23. A template declaration is on its own line. Constructor initializers break before `:`, one initializer per line.
24. Arguments and parameters are not bin-packed. They are all on one line, or one per line.
25. Includes are sorted and grouped, with a blank line between groups: the file's own header, `<rf/...>`, `<ecs/...>`, `<gtest/...>`, then system headers.
26. Anonymous namespaces are allowed only at file scope of a `.cpp`, never nested, never in a header.
27. No blank line immediately after `{` or immediately before `}`. That includes namespaces. Never two blank lines in a row.
28. A blank line before and after `if` / `else`, `for`, `while`, `do`, and `switch`, except at the start or end of a scope. A comment directly above the block is part of the block. `else` stays in the same chain, with no blank line inside the chain.
29. Comments and docs are English only, and only for a non-obvious why. `README.md` and docs do not mention engines or consumers.
30. `.grok/skills/render-framework/SKILL.md` always matches the code. Any pull request that changes the API or the behavior updates it. Callers may symlink that file the same way this repo symlinks the ECSFramework skill.
31. TDD. A failing test, then the minimum code, then refactor. One `PLAN.md` task at a time.
32. Edge cases are required: 0, 1, many, max, an empty world, full capacity, a stale entity, an empty query, a dependency cycle, and 1 vs N threads.
33. After every C++ edit, run clang-format and then `tools/check_style.py`.
34. The pre-commit hook runs clang-format, `tools/check_style.py`, the Debug build, and the tests. No `--no-verify`. No commit with a red test. There is no CI. Install the hook with `tools/install_hooks.sh`.
35. Commit prefixes are `feat:`, `test:`, `fix:`, `docs:`, and `build:`. Do not mix those in one commit.
36. MSVC 2022 uses `/W4 /WX /permissive-`. clang and gcc use `-Wall -Wextra -Wpedantic -Werror`. CMake is at least 3.24. Debug and Release both build.
37. Merge only after a verified build and green tests on current `main`, with no conflicts, reverts, or hacks. Do not force-push `main`.

Rules 26, 27, and 28, and the system-header boundary in rule 4, are checked by `tools/check_style.py`.

## Determinism contract

This repeats the normative rule so it cannot be read as a style hint.

- Identical `World` contents produce an identical `RenderScene` extraction. Identical `RenderScene` input produces an identical command stream, identical sort keys, identical batches, and an identical `command_hash`.
- That identity holds for thread count 1 and for any larger thread count the caller passes. It holds again in the same process after allocators have returned different addresses.
- Do not iterate `std::unordered_map` or `std::unordered_set` to produce output. Do not sort by pointer address. Do not read a clock. Do not reduce floats across threads.
- Every ordered container uses a key that includes the full tie-break (entity index and generation, or the stable light id). The sort itself is `std::stable_sort`.
- `command_hash` is computed on the calling thread after the stream is complete. The algorithm and the canonical float rules (`-0` becomes `+0`, non-finite values return `EStatus::InvalidArgument`) are in `docs/design.md`.
- Do not compile the libraries with `-ffast-math` or `/fp:fast`.
- A later task adds `CommandBuild.one_thread_matches_n_threads`. It is mandatory before any parallel build is considered done. The plan also requires a range counter so a build that ignores `thread_count` cannot pass that test by accident.
- Pixel tests may use a tolerance. They are not the determinism check.

## Modules

| CMake target | Namespace | May include |
| --- | --- | --- |
| `Rendering.Core` | `rf`, `rf::core` | `<rf/...>`, system C++ headers |
| `Rendering.ECS` | `rf::ecs` | Core, `<ecs/...>`, system C++ headers |
| `Rendering.Backend.OpenGL` | `rf::gl`, `rf::platform` | Core, `src/gl/**`, Win32/WGL or X11/GLX, OpenGL |

`rf::platform` is a namespace inside `Rendering.Backend.OpenGL`, not a fourth CMake target. A second graphics backend is the point at which platform sources move to their own target. Dependency direction is ECS to Core, ECS to ECSFramework, and the OpenGL backend to Core. Core knows nothing about OpenGL or ECS.

## Verification before a pull request

Debug and Release, gcc and clang, on Linux. MSVC 2022 on Windows when a Windows machine is available. `ctest` green. clang-format and `tools/check_style.py` clean. The hook has been installed and has run on the commits.
