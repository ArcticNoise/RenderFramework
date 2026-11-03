---
name: render-framework
description: Public API of the rf render framework. Read this before including headers under include/rf. Update it in the same change as any API or behavior change.
---

# Render framework

C++20 static libraries. Namespace root `rf`. Public headers are only under `include/rf/`. The umbrella is `include/rf/rf.hpp`.

This document matches the `rf` headers. Lights, the camera matrix, the command stream, the backend, and ECS extraction are specified in `docs/design.md` and are not in the `rf` headers yet. Status, the four handle types, and the material and sprite scene storage below are. The ECS calls in `docs/design.md` match the pinned submodule headers: `ecs::Entity` (`index`, `generation`, `is_null()` when `index == 0`), `SystemContext` (`world()`, `dt()`, `frame()`, `each`, `create` / `destroy` / `add` / `remove`), `set_singleton` / `singleton` (`const T*`), `Reads` / `Writes`, `EPhase` (`Early`, `Update`, `Late`), `Result` / `EStatus`, and `World::state_hash()`.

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

## Status

`include/rf/core/EStatus.hpp`

```cpp
enum class EStatus : std::uint8_t
{
    Ok = 0,
    InvalidArgument,
    OutOfMemory,
    OutOfCapacity,
    StaleHandle,
    Unsupported,
    BackendFailure,
};
```

`rf::core::EStatus` is the status returned by functions that can fail. `Ok` is zero. This is not `ecs::EStatus`.

## Handles

One header per type:

| Type | Header |
| --- | --- |
| `TextureHandle` | `include/rf/core/texture_handle.hpp` |
| `BufferHandle` | `include/rf/core/buffer_handle.hpp` |
| `MaterialHandle` | `include/rf/core/material_handle.hpp` |
| `PipelineHandle` | `include/rf/core/pipeline_handle.hpp` |

```cpp
struct TextureHandle
{
    std::uint32_t index = 0;
    std::uint32_t generation = 0;

    constexpr bool operator==(const TextureHandle& other) const;
    constexpr bool operator<(const TextureHandle& other) const;
};
```

`BufferHandle`, `MaterialHandle`, and `PipelineHandle` have the same two fields and the same two members. `operator==` is true when both fields are equal. `operator<` compares `index`, then `generation`. Both operators are members. A default-constructed handle is `{0, 0}`.

## Blend mode

`include/rf/core/EBlendMode.hpp`

```cpp
enum class EBlendMode : std::uint8_t
{
    Opaque = 1,
    Alpha,
    Premultiplied,
};
```

`Opaque` is 1, `Alpha` is 2, `Premultiplied` is 3.

## Material

`include/rf/core/material_desc.hpp`

```cpp
struct MaterialDesc
{
    TextureHandle albedo{};
    TextureHandle normal{};
    EBlendMode blend = EBlendMode::Opaque;
    float alpha_cutoff = 0.0f;
};
```

A default desc is an empty albedo, an empty normal, `Opaque`, and `alpha_cutoff == 0`. That default is not a valid material. `alpha_cutoff` is `0` when cutout is off. The record is trivially copyable and trivially destructible.

## Sprite

`include/rf/core/sprite_instance.hpp`

```cpp
struct SpriteInstance
{
    float x = 0.0f;
    float y = 0.0f;
    float rotation = 0.0f;
    float scale_x = 0.0f;
    float scale_y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    float uv_rect[4]{};
    float color[4]{};
    std::uint32_t layer = 0;
    MaterialHandle material{};
    std::uint32_t entity_index = 0;
    std::uint32_t entity_generation = 0;
};
```

A default sprite is zeroed, including an empty material and tie-break `{0, 0}`. The pivot is the center. `width` and `height` are world units before scale. `rotation` is radians, counterclockwise, y-up. `uv_rect` is `u0, v0, u1, v1`. `color` is a linear RGBA multiplier. `entity_index` and `entity_generation` are the tie-break. The record is trivially copyable and trivially destructible.

## Scene storage

`include/rf/core/render_scene.hpp`

```cpp
struct RenderScene
{
    SpriteInstance* sprites = nullptr;
    std::uint32_t sprite_count = 0;
    std::uint32_t sprite_capacity = 0;
    MaterialDesc* materials = nullptr;
    std::uint32_t material_count = 0;
    std::uint32_t material_capacity = 0;
};

EStatus fill_materials(
    RenderScene& scene,
    const MaterialDesc* source,
    std::uint32_t count,
    MaterialHandle* handles);

EStatus fill_sprites(RenderScene& scene, const SpriteInstance* source, std::uint32_t count);
```

The caller owns the arrays. A default scene is empty. `RenderScene` is trivially copyable and trivially destructible. Neither function allocates. On failure, the count, the destination prefix, and `handles` are unchanged. The source range and the destination prefix must not overlap.

`fill_materials` checks in order: a null `source` when `count > 0` is `InvalidArgument`; any `normal.generation == 0` is `InvalidArgument`; `count > material_capacity` is `OutOfCapacity`; a null `materials` or a null `handles` when `count > 0` is `InvalidArgument`. On success it copies each desc into `materials[i]`, writes `MaterialHandle{i, 1}`, and sets `material_count = count`. An empty albedo is allowed. Count `0` sets `material_count` to `0` and does not read `source` or `handles`.

`fill_sprites` checks in order: `count > sprite_capacity` is `OutOfCapacity` (capacity `0` rejects a count of `1` before a null source is considered); a null `source` or a null `sprites` when `count > 0` is `InvalidArgument`. On success it assigns each sprite into `sprites[i]` and sets `sprite_count = count`. The copy keeps `-0` and does not reject non-finite floats. Count `0` sets `sprite_count` to `0` and does not read or write sprite elements. The write starts at index `0`.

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
