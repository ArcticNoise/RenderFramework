# RenderFramework

Cross-platform 2D render framework. C++20, CMake 3.24 or newer, static libraries.

## Build

```sh
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug --parallel
ctest --test-dir build/debug --output-on-failure

cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release
cmake --build build/release --parallel
ctest --test-dir build/release --output-on-failure
```

gcc and clang are both supported. Pass `-DCMAKE_CXX_COMPILER=clang++` for clang. On Windows, generate a Visual Studio 2022 project and build Debug and Release. The CMake lists set MSVC `/W4 /WX /permissive-`.

Warnings are errors. The libraries compile without exceptions and without RTTI. Do not add `-ffast-math` or `/fp:fast`.

## Layout

| Target | Role |
| --- | --- |
| `Rendering.Core` | Scene, commands, batching. No OpenGL and no ECS. |
| `Rendering.ECS` | Reads an ECSFramework world and fills a `RenderScene`. |
| `Rendering.Backend.OpenGL` | OpenGL 4.1 core, plus the window, input, and context layer. On Linux the static library links `libX11` and `libGL`. On Windows it links `user32`, `gdi32`, and `opengl32`. |

Public headers are under `include/rf/`. `include/rf/rf.hpp` includes every public header that does not include `<ecs/...>`. `include/rf/ecs/sprite_renderer.hpp`, `scene_binding.hpp`, and `extract_sprites.hpp` include `<ecs/...>`. Include `extract_sprites.hpp` from a translation unit that links `Rendering.ECS`. `extract.hpp` is in the umbrella.

## ECSFramework

`.gitmodules` records `third_party/ECSFramework` as `https://github.com/ArcticNoise/ECSFramework.git`. The gitlink is `a739570b36535030a8b6eadec13f26767a5c1464`. Checkout:

```sh
git submodule update --init third_party/ECSFramework
```

CMake always calls `add_subdirectory(third_party/ECSFramework)` and links `Rendering.ECS` to `ECSFramework::ECSFramework` (static by default). Configure fails when that checkout is missing.

`.grok/skills/ecs-framework/SKILL.md` is a symlink to the skill inside that submodule. On Windows, clone with symlinks enabled (`core.symlinks=true`).

## Hook

```sh
./tools/install_hooks.sh
```

The hook is `tools/githooks/pre-commit`. On staged C++ it runs clang-format and `tools/check_style.py`. It then configures `build` (or `RF_BUILD_DIR`) as Debug if needed, builds the `rf_tests` target, and runs `ctest`. `clang-format` must be on `PATH`. The first configure also sets `core.hooksPath`.

## Tests

Core and ECS tests are headless and assert on the command stream. Window tests open a hidden X11 window, poll, and destroy. They run when `DISPLAY` is set, including under Xvfb, and skip when it is unset. A window create with no display returns `BackendFailure`. Those tests do not create a GL context.

Context tests create an offscreen OpenGL 4.1 core context. On Linux that is a GLX pbuffer. They skip when `DISPLAY` is unset or when a 4.1 core context cannot be created. A context create with no display returns `BackendFailure`. Set `LIBGL_ALWAYS_SOFTWARE=1` so Mesa uses llvmpipe. The test then requires `llvmpipe` in `GL_RENDERER`.

Device tests create textures, buffers, and pipelines on that offscreen context. Checks that only reject a bad description, a stale handle, or a bad frame count do not need a display. Create, upload, and shader tests skip when `DISPLAY` is unset or a 4.1 core context cannot be created.

A shaded sprite submits one instanced draw. The committed images are `tests/gl/golden/sprite_1x1.rgba` and `tests/gl/golden/sprite_4x4.rgba`: ASCII `width height`, then `R G B A` in `glReadPixels` order. They were computed from the lighting formula in `docs/design.md` and checked on llvmpipe. Channel tolerance is 1. When `GL_RENDERER` does not contain `llvmpipe`, that comparison is skipped after an exact clear check.

```sh
LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a ctest --test-dir build --output-on-failure
```

The GL loader sources `src/gl/generated/gl_functions.hpp` and `gl_functions.cpp` are committed. Configure and build do not run `tools/gen_gl_loader.py` and do not download the registry. The pins are `tools/khronos/gl.xml`, `glx.xml`, and `wgl.xml` (Apache-2.0), with the upstream URL and SHA-256 in `tools/gl_loader.lock`. Regenerate by hand, when that pin changes, with `python3 tools/gen_gl_loader.py`. That command needs `clang-format` on `PATH`. The loader is not a public header.

## Performance harness

`rf_perf` times `rf::ecs::extract`, `build_commands`, and `submit` from outside the libraries. It is not a GoogleTest. It prints median and p95 milliseconds and does not fail when a run is slower than the budgets in `docs/design.md`. The scene, the hash check, and the report fields are specified there. CPU times are the numbers to compare. A llvmpipe submit time is not the GPU budget.

`RF_BUILD_PERF` defaults to ON. `-DRF_BUILD_PERF=OFF` omits the executable. The smoke test `rf_perf_smoke` runs `rf_perf --sprites 8 --warmup 1 --samples 2` and checks `scenes_reported best realistic`. It does not check milliseconds. Submit in that smoke needs `DISPLAY` (Xvfb is enough). With no display the CPU sections still run and submit is skipped. `--scene best`, `--scene realistic`, or `--scene both` selects the report. The default is both.

Measure a Release build:

```sh
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release
cmake --build build/release --target rf_perf --parallel
LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a ./build/release/rf_perf
```

`--threads` sets N. The default is the machine's hardware concurrency, or 1 when that value is 0. The binary also times `thread_count` 1, and `thread_count` 8 when N is not 8. `--warmup` defaults to 10 and `--samples` to 50. `--submit-warmup` and `--submit-samples` default to those same counts. The report includes the host name and the CPU count.
