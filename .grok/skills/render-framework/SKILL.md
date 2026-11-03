---
name: render-framework
description: Public API of the rf render framework. Read this before including headers under include/rf. Update it in the same change as any API or behavior change.
---

# Render framework

C++20 static libraries. Namespace root `rf`. Public headers are only under `include/rf/`. The umbrella is `include/rf/rf.hpp`.

This document matches the `rf` headers. Scene types, the backend, and ECS extraction are specified in `docs/design.md` and are not in the `rf` headers yet. The ECS calls in that section match the pinned submodule headers: `ecs::Entity` (`index`, `generation`, `is_null()` when `index == 0`), `SystemContext` (`world()`, `dt()`, `frame()`, `each`, `create` / `destroy` / `add` / `remove`), `set_singleton` / `singleton` (`const T*`), `Reads` / `Writes`, `EPhase` (`Early`, `Update`, `Late`), `Result` / `EStatus`, and `World::state_hash()`.

## Libraries

| CMake target | Namespace | Header | `ModuleInfo::name()` |
| --- | --- | --- | --- |
| `Rendering.Core` | `rf::core` | `include/rf/core/module_info.hpp` | `Rendering.Core` |
| `Rendering.ECS` | `rf::ecs` | `include/rf/ecs/module_info.hpp` | `Rendering.ECS` |
| `Rendering.Backend.OpenGL` | `rf::gl` | `include/rf/gl/module_info.hpp` | `Rendering.Backend.OpenGL` |

```cpp
struct ModuleInfo
{
    static const char* name();
};
```

`name()` is a non-null string literal. It does not allocate.

## Version

`include/rf/version.hpp`

```cpp
struct Version
{
    int major;
    int minor;
    int patch;

    static constexpr Version current();

    constexpr bool operator==(const Version& other) const;
};
```

`Version::current()` returns `{RF_VERSION_MAJOR, RF_VERSION_MINOR, RF_VERSION_PATCH}`, which is `{0, 1, 0}`. `operator==` compares the three integers. It is a member.

## Macros

`include/rf/macros.hpp`

| Macro | Value |
| --- | --- |
| `RF_VERSION_MAJOR` | `0` |
| `RF_VERSION_MINOR` | `1` |
| `RF_VERSION_PATCH` | `0` |

Do not define these before including a public header.
