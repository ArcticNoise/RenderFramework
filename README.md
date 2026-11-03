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

Public headers are under `include/rf/`. `include/rf/rf.hpp` includes them.

## ECSFramework

`.gitmodules` records `third_party/ECSFramework` as `https://github.com/ArcticNoise/ECSFramework.git`. This tree has no gitlink yet, so `git submodule update --init` cannot check the directory out. Configure still succeeds, and `Rendering.ECS` links only `Rendering.Core` until the pin exists.

After a pin is committed:

```sh
git submodule update --init third_party/ECSFramework
```

When `third_party/ECSFramework/CMakeLists.txt` is present, CMake links the target named by `RF_ECS_TARGET`, or the first of `ECSFramework`, `ecs`, and `ecs_framework`.

`.grok/skills/ecs-framework/SKILL.md` is a symlink to the skill inside that submodule. On Windows, clone with symlinks enabled (`core.symlinks=true`).

## Hook

```sh
./tools/install_hooks.sh
```

The hook runs clang-format in check mode, `tools/check_style.py`, a Debug build in `build/hook`, and `ctest`. clang-format 15 or newer must be on `PATH` (`clang-format` or `clang-format-18`).

## Tests

Core and ECS tests are headless and will assert on the command stream. Backend tests will use an offscreen OpenGL 4.1 context. On Linux that is a GLX pbuffer. Set `LIBGL_ALWAYS_SOFTWARE=1` so Mesa uses llvmpipe. If `DISPLAY` is unset, start Xvfb first. The current tests only check that each library links and reports its name.
