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
| `Rendering.Backend.OpenGL` | OpenGL 4.1 core, plus the window, input, and context layer. |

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

## Performance

`rf_perf` is a separate binary. It is not a test and it does not assert a frame budget. From a Release build:

```sh
./build/release/rf_perf
```

It times `extract` and `build_commands` for 100000 sprites and 8 materials, at 1, 4, and 8 threads, after 10 warmup iterations and 50 samples. It prints the host, the median milliseconds, and the `command_hash`. The hash is the same at every thread count or the process exits non-zero.

## Tests

Core and ECS tests are headless and will assert on the command stream. Backend tests will use an offscreen OpenGL 4.1 context. On Linux that is a GLX pbuffer. Set `LIBGL_ALWAYS_SOFTWARE=1` so Mesa uses llvmpipe. If `DISPLAY` is unset, start Xvfb first. The current tests only check that each library links and reports its name.
