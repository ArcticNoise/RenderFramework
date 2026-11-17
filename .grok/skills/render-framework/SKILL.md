---
name: render-framework
description: Public API of the rf render framework. Read this before including headers under include/rf. Update it in the same change as any API or behavior change.
---

# Render framework

C++20 static libraries. Namespace root `rf`. Public headers are only under `include/rf/`. The umbrella is `include/rf/rf.hpp`.

This document matches the `rf` headers. The GL loader is not a public header; it is described below and lives in `src/gl/generated/`. Status, the four handle types, the material and sprite scene storage, the camera matrix, the sort keys, the command build, the frame ring, ECS extraction, the platform window and offscreen GL context, and the device seam with `GlDevice` below are. The performance harness is not a header; see the end of this file. `include/rf/rf.hpp` includes `extract.hpp`. It does not include `sprite_renderer.hpp`, `scene_binding.hpp`, or `extract_sprites.hpp`, because those include `<ecs/...>`. Include `extract_sprites.hpp` from a translation unit that links `Rendering.ECS`. The ECS calls match the pinned submodule headers: `ecs::Entity` (`index`, `generation`, `is_null()` when `index == 0`), `SystemContext` (`world()`, `dt()`, `frame()`, `each`, `create` / `destroy` / `add` / `remove`), `set_singleton` / `singleton` (`const T*`), `Reads` / `Writes`, `EPhase` (`Early`, `Update`, `Late`), `Result` / `EStatus`, and `World::state_hash()`.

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

A default sprite is zeroed, including an empty material and tie-break `{0, 0}`. The pivot is the center. `width` and `height` are world units before scale. `rotation` is radians, counterclockwise, y-up. `uv_rect` is `u0, v0, u1, v1`. `color` is a linear RGBA multiplier. `entity_index` and `entity_generation` are the tie-break. The record is trivially copyable and trivially destructible. `fill_sprites` reads this record and `sprite_key` packs it. The scene does not store an array of them.

## Sprite columns

One header per record. None has a default member initializer. Value-initialization zeroes every field. Each record is trivially copyable and trivially destructible. The pivot is the center and is not stored. The pipeline index is not stored.

| Type | Header | Fields |
| --- | --- | --- |
| `SpritePosition` | `include/rf/core/sprite_position.hpp` | `float x, y` |
| `SpriteSize` | `include/rf/core/sprite_size.hpp` | `float scale_x, scale_y, width, height` |
| `SpriteRotation` | `include/rf/core/sprite_rotation.hpp` | `float angle, cos_angle, sin_angle` |
| `SpriteUv` | `include/rf/core/sprite_uv.hpp` | `float u0, v0, u1, v1` |
| `SpriteColor` | `include/rf/core/sprite_color.hpp` | `float r, g, b, a` |
| `SpriteBatchKey` | `include/rf/core/sprite_batch_key.hpp` | `layer`, `material_index`, `material_generation`, `entity_index`, `entity_generation` as `uint32_t` |

`fill_sprites` and `extract` copy `angle` from `rotation`, including `-0` and non-finite values. `angle == 0`, including `-0`, stores `cos_angle = 1` and `sin_angle = +0` and does not call sine. A non-finite angle stores both derived fields as the quiet NaN `0x7fc00000` and does not call sine. Any other angle stores `deterministic_sincos`: a fixed double polynomial, no libm call. For `|angle| <= 8192` the absolute error against `std::sin` and `std::cos` is at most `1e-6`, and the bits match across MSVC and gcc/clang. `build_commands` multiplies that stored pair and does not call sine.

## Light type

`include/rf/core/ELightType.hpp`

```cpp
enum class ELightType : std::uint8_t
{
    Ambient = 1,
    Directional,
    Point,
    Spot,
};
```

`Ambient` is 1, `Directional` is 2, `Point` is 3, and `Spot` is 4. Zero is not a named type.

## Light

`include/rf/core/light.hpp`

```cpp
struct Light
{
    ELightType type;
    float position_x;
    float position_y;
    float direction_x;
    float direction_y;
    float color_r;
    float color_g;
    float color_b;
    float intensity;
    float range;
    float inner_angle;
    float outer_angle;
    std::uint32_t tie;
};
```

There are no default member initializers. Value-initialization zeroes every field, including a type of `0`. The record is trivially copyable and trivially destructible. Angles are radians. `direction_*` is the direction light travels. `build_commands` reads the scene light list. `GlDevice::submit` shades from that list.

## Light tile

`include/rf/core/light_tile.hpp`

```cpp
constexpr std::uint32_t k_tile_size = 128;
constexpr std::uint32_t k_max_lights_per_tile = 16;
constexpr std::uint32_t k_max_directional_lights = 4;
constexpr std::uint32_t k_max_lights = 256;

struct LightTile
{
    std::uint32_t count;
    std::uint32_t indices[k_max_lights_per_tile];
};
```

There are no default member initializers. Value-initialization zeroes the record. The record is trivially copyable and trivially destructible. `indices[i]` for `i < count` indexes the scene light array. Later slots are `0`. Tiles are 128 pixels. A tile stores at most 16 point or spot lights. The scene holds at most 4 directional lights and 256 lights.

## Camera

`include/rf/core/camera.hpp`

```cpp
struct Camera
{
    float center_x;
    float center_y;
    float half_extent_y;
    float aspect;
    std::uint32_t viewport_x;
    std::uint32_t viewport_y;
    std::uint32_t viewport_width;
    std::uint32_t viewport_height;
    float clear_r;
    float clear_g;
    float clear_b;
    float clear_a;
};
```

There are no default member initializers. Value-initialization zeroes every field. `aspect` is width divided by height. `half_extent_y` is half the visible world height. World and window are y-up. The viewport origin, a non-zero viewport extent, and `clear_*` are not matrix terms.

## Camera matrices

`include/rf/core/camera_matrices.hpp`

```cpp
struct CameraMatrices
{
    float clip[16];
};

EStatus camera_matrices(const Camera& camera, CameraMatrices& out);
```

`clip` is a column-major orthographic matrix, 16 floats. The header forward-declares `Camera`. `camera_matrices` returns `EStatus` and does not throw. On failure `out` is unchanged. Checks, in order: `aspect == 0` (including `-0`), then `half_extent_y == 0` (including `-0`), then `viewport_width == 0` or `viewport_height == 0`. A negative `aspect` or a negative `half_extent_y` is valid. A negative `aspect` flips index 0. A negative `half_extent_y` flips index 5 and also index 0, because `half_x` is the product.

On success every element is written. `half_x` is `half_extent_y * aspect`. The stored values are the IEEE-754 results of these expressions: index 0 is `1 / half_x`, index 5 is `1 / half_extent_y`, index 10 is `-1`, index 12 is `-center_x / half_x`, index 13 is `-center_y / half_extent_y`, index 15 is `1`, and every other index is `+0`. Index 10 is the OpenGL clip `m22` for near `-1` and far `1`. Translation is at indices 12 and 13.

For center `(0, 0)`, `half_extent_y == 1`, `aspect == 1`, and any non-zero viewport extent, the bits are `+1` at 0, 5, and 15, `-1` at 10, `-0` at 12 and 13, and `+0` elsewhere. A second call with the same `Camera` writes the same 16 bits. The function does not allocate. `CameraMatrices` is trivially copyable and trivially destructible. Value-initialization zeroes `clip`.

## Scene storage

`include/rf/core/render_scene.hpp`

```cpp
struct RenderScene
{
    Camera camera{};
    SpritePosition* positions = nullptr;
    SpriteSize* sizes = nullptr;
    SpriteRotation* rotations = nullptr;
    SpriteUv* uvs = nullptr;
    SpriteColor* colors = nullptr;
    SpriteBatchKey* batch_keys = nullptr;
    std::uint32_t sprite_count = 0;
    std::uint32_t sprite_capacity = 0;
    Light* lights = nullptr;
    std::uint32_t light_count = 0;
    std::uint32_t light_capacity = 0;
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

The header forward-declares `Light` and the six column records. The caller owns the arrays. A default scene is a zero camera, null arrays, and zero counts. `camera` is value-initialized. The six columns sit before the light span. Each column has `sprite_capacity` elements. `RenderScene` is trivially copyable and trivially destructible. Neither fill function allocates, and neither reads or writes `camera` or `lights`. On failure, the count, the destination prefix, and `handles` are unchanged. The source range and the destination columns must not overlap.

`fill_materials` checks in order: a null `source` when `count > 0` is `InvalidArgument`; any `normal.generation == 0` is `InvalidArgument`; `count > material_capacity` is `OutOfCapacity`; a null `materials` or a null `handles` when `count > 0` is `InvalidArgument`. On success it copies each desc into `materials[i]`, writes `MaterialHandle{i, 1}`, and sets `material_count = count`. An empty albedo is allowed. Count `0` sets `material_count` to `0` and does not read `source` or `handles`.

`fill_sprites` checks in order: `count > sprite_capacity` is `OutOfCapacity` (capacity `0` rejects a count of `1` before a null source is considered); a null `source` when `count > 0` is `InvalidArgument`; then a null `positions`, `sizes`, `rotations`, `uvs`, `colors`, or `batch_keys` when `count > 0` is `InvalidArgument`, in that order. On success it writes each column at index `i` from `source[i]` and sets `sprite_count = count`. Position, size, uv, color, and angle bits are copied, including `-0`. Sine and cosine follow the sprite-column rule. Count `0` sets `sprite_count` to `0` and does not read or write sprite elements. The write starts at index `0`.

## Sort key

`include/rf/core/sort_key.hpp`

```cpp
struct SortKey
{
    std::uint64_t value;

    constexpr bool operator==(const SortKey& other) const;
    constexpr bool operator<(const SortKey& other) const;
};

constexpr SortKey pack_sort_key(
    std::uint8_t pass,
    std::uint8_t layer,
    std::uint16_t pipeline_index,
    std::uint16_t material_index,
    std::uint16_t sequence);

constexpr void unpack_sort_key(
    const SortKey& key,
    std::uint8_t& pass,
    std::uint8_t& layer,
    std::uint16_t& pipeline_index,
    std::uint16_t& material_index,
    std::uint16_t& sequence);

constexpr EStatus sort_pass(EBlendMode blend, std::uint8_t& pass);
```

`pack_sort_key` writes one `uint64_t`, high bits first, and `unpack_sort_key` reads it back. Every argument fits its field. A packed key unpacks to the same five integers. A second pack of the same arguments writes the same bits. `operator==` compares `value`. `operator<` compares `value`. Both are members. There is no default member initializer. Value-initialization stores `0`. `SortKey` is trivially copyable and trivially destructible. The functions do not allocate.

| Bits | Width | Field |
| --- | --- | --- |
| 63..56 | 8 | pass |
| 55..48 | 8 | `layer` |
| 47..32 | 16 | pipeline index |
| 31..16 | 16 | material index |
| 15..0 | 16 | sequence |

`sort_pass` writes the pass byte. `Opaque` writes `0`. `Alpha` and `Premultiplied` both write `1`. Any other enumerator value is `InvalidArgument` and leaves `pass` unchanged. The low 16 bits are the sequence, so two batches with two sequences differ there. The field holds `0` through `65535`.

## Sprite key

`include/rf/core/sprite_key.hpp`

```cpp
struct SpriteKey
{
    std::uint64_t hi;
    std::uint64_t lo;

    constexpr bool operator==(const SpriteKey& other) const;
    constexpr bool operator<(const SpriteKey& other) const;
};

constexpr SpriteKey pack_sprite_key(
    std::uint8_t pass,
    std::uint8_t layer,
    std::uint16_t pipeline_index,
    std::uint32_t material_index,
    std::uint32_t entity_index,
    std::uint32_t entity_generation);

constexpr void unpack_sprite_key(
    const SpriteKey& key,
    std::uint8_t& pass,
    std::uint8_t& layer,
    std::uint16_t& pipeline_index,
    std::uint32_t& material_index,
    std::uint32_t& entity_index,
    std::uint32_t& entity_generation);

constexpr EStatus sprite_key(
    const SpriteInstance& sprite,
    EBlendMode blend,
    std::uint32_t pipeline_index,
    SpriteKey& out);
```

`operator<` compares `hi`, then `lo`. `operator==` is true when both words are equal. Both are members. `pack_sprite_key` writes the bits below and `unpack_sprite_key` reads them back. Each argument fits its field. A second pack writes the same bits. There are no default member initializers. Value-initialization stores `0`. `SpriteKey` is trivially copyable and trivially destructible. The functions do not allocate.

| Word | Field |
| --- | --- |
| hi bits 63..56 | pass |
| hi bits 55..48 | layer |
| hi bits 47..32 | pipeline index |
| hi bits 31..0 | material index |
| lo bits 63..32 | `entity_index` |
| lo bits 31..0 | `entity_generation` |

`sprite_key` packs one sprite. The pass comes from `sort_pass(blend)`. The layer is `sprite.layer`. The pipeline index is the argument. The material index is `sprite.material.index`. The entity fields are `sprite.entity_index` and `sprite.entity_generation`. It checks, in order: a blend other than `Opaque`, `Alpha`, or `Premultiplied` is `InvalidArgument`; `sprite.layer > 255` is `InvalidArgument`; `pipeline_index > 65535` is `InvalidArgument`. On failure `out` is unchanged. Two sprites that share a pass, a layer, a pipeline, and a material index order by entity index, then generation.

## Command type

`include/rf/core/ECommandType.hpp`

```cpp
enum class ECommandType : std::uint8_t
{
    Clear = 1,
    SetCamera,
    DrawSprites,
};
```

`Clear` is 1, `SetCamera` is 2, and `DrawSprites` is 3.

## Draw command

`include/rf/core/draw_sprites_command.hpp`

```cpp
struct DrawSpritesCommand
{
    SortKey sort_key;
    PipelineHandle pipeline;
    MaterialHandle material;
    std::uint32_t first_instance;
    std::uint32_t instance_count;
};
```

There are no default member initializers. Value-initialization zeroes the record. The record is trivially copyable and trivially destructible.

## Build stats

`include/rf/core/build_stats.hpp`

```cpp
struct BuildStats
{
    std::uint32_t sprite_count;
    std::uint32_t batch_count;
    std::uint32_t clipped_lights;
    std::uint32_t ranges_used;
};
```

There are no default member initializers. Value-initialization zeroes the record. The record is trivially copyable and trivially destructible. `ranges_used` is a debug counter. `command_hash` does not read it.

## GPU sprite instance

`include/rf/core/gpu_sprite_instance.hpp`

```cpp
struct GpuSpriteInstance
{
    float world_xx;
    float world_xy;
    float world_tx;
    float world_yx;
    float world_yy;
    float world_ty;
    float u0;
    float v0;
    float u1;
    float v1;
    float color_r;
    float color_g;
    float color_b;
    float color_a;
};
```

There are no default member initializers. Value-initialization zeroes the record. The record is trivially copyable and trivially destructible. It is 14 floats, 56 bytes. The header `static_assert`s that size, trivial copy, and trivial destruction.

## Command stream

`include/rf/core/command_stream.hpp`

```cpp
struct CommandStream
{
    float clear_r;
    float clear_g;
    float clear_b;
    float clear_a;
    CameraMatrices camera;
    DrawSpritesCommand* draws;
    std::uint32_t draw_count;
    std::uint32_t draw_capacity;
    GpuSpriteInstance* instances;
    std::uint32_t instance_count;
    std::uint32_t instance_capacity;
    BuildStats stats;
    std::uint32_t viewport_x;
    std::uint32_t viewport_y;
    std::uint32_t viewport_width;
    std::uint32_t viewport_height;
    const MaterialDesc* materials;
    std::uint32_t material_count;
    const Light* lights;
    std::uint32_t light_count;
    LightTile* tiles;
    std::uint32_t tile_count;
    std::uint32_t tile_capacity;
    std::uint32_t tiles_x;
    std::uint32_t tiles_y;

    std::uint64_t command_hash() const;
};
```

The header includes `camera_matrices.hpp` and `build_stats.hpp` and forward-declares `DrawSpritesCommand`, `GpuSpriteInstance`, `MaterialDesc`, `Light`, and `LightTile`. There are no default member initializers. Value-initialization zeroes every field. The record is trivially copyable and trivially destructible. `command_hash` reads the stream. It does not build one and it does not allocate. `draw_count == 0` does not read `draws`, `instances`, `materials`, `lights`, or the viewport. `instance_count == 0` does not read `instances`. `tile_count == 0` does not read `tiles`.

`viewport_*` is the shaded-draw rectangle, lower left, y-up, in pixels. `materials` is the table a draw's material handle indexes. `lights` is the forward-light list copied from the scene. `tiles` is caller-owned storage the build fills. `build_commands` copies the viewport from the camera. It does not write `materials`, `material_count`, the `tiles` pointer, or `tile_capacity`. `viewport_*`, `materials`, `material_count`, `lights`, and `light_count` are not hashed. `tile_count == 0` appends no tile bytes.

`command_hash` is FNV-1a 64. Offset basis `14695981039346656037`. Prime `1099511628211`. `-0` becomes `+0` as a float is appended. Every other float is its IEEE-754 bits. Integers are little-endian. The type byte is not padded.

1. `u32` `stats.sprite_count`, `u32` `stats.batch_count`, `u32` `stats.clipped_lights`.
2. `u32` command count, which is `2 + draw_count`.
3. `u8` `ECommandType::Clear`, then `clear_r`, `clear_g`, `clear_b`, `clear_a`.
4. `u8` `ECommandType::SetCamera`, then `camera.clip[0]` through `camera.clip[15]`.
5. Each draw: `u8` `ECommandType::DrawSprites`, then `sort_key.value` as `u64`, `pipeline.index`, `pipeline.generation`, `material.index`, `material.generation`, `first_instance`, `instance_count`.
6. `u32` `instance_count`, then each instance field in declaration order.
7. When `tile_count > 0`: `u32` `tile_count`, `u32` `tiles_x`, `u32` `tiles_y`, then each tile as `u32` `count` and 16 `u32` indices.

`ranges_used`, the capacities, the pointers, `viewport_*`, `material_count`, and `light_count` are not hashed. `tiles_x` and `tiles_y` are hashed only as part of step 7.

## Build description

`include/rf/core/build_desc.hpp`

```cpp
struct BuildDesc
{
    std::uint32_t thread_count;
};
```

There is no default member initializer. Value-initialization stores `0`. The record is trivially copyable and trivially destructible.

## Command build

`include/rf/core/build_commands.hpp`

```cpp
EStatus build_commands(const RenderScene& scene, const BuildDesc& desc, CommandStream& out);
```

The header includes `EStatus.hpp` and forward-declares `RenderScene`, `BuildDesc`, and `CommandStream`. The function does not throw. On failure `out` is unchanged. `thread_count == 1` does not spawn a thread and writes instances on the caller. `thread_count == 0` is `InvalidArgument` and does not read the scene. `thread_count > 1` splits the sprites across `ranges_used` workers. `ranges_used` is `0` when `sprite_count == 0`, and `min(thread_count, sprite_count)` otherwise. It is not part of `command_hash`.

Checks, in order:

1. `thread_count == 0` is `InvalidArgument`.
2. `sprite_count > sprite_capacity` is `InvalidArgument`.
3. `sprite_count > 0` and a null column is `InvalidArgument`, in the order `positions`, `sizes`, `rotations`, `uvs`, `colors`, `batch_keys`.
4. `material_count > material_capacity` is `InvalidArgument`.
5. `material_count > 0` and `materials == nullptr` is `InvalidArgument`.
6. For each sprite: a non-finite float (`positions.x`, `positions.y`, `rotations.angle`, `sizes.scale_x`, `sizes.scale_y`, `sizes.width`, `sizes.height`, `uvs` in `u0, v0, u1, v1` order, `colors` in `r, g, b, a` order) is `InvalidArgument`; `batch_keys.material_index >= material_count` or `batch_keys.material_generation != 1` is `StaleHandle`; the material blend selects pipeline `0` (`Opaque`), `1` (`Alpha`), or `2` (`Premultiplied`); `sprite_key` then rejects a bad blend or `layer > 255` with `InvalidArgument`; `batch_keys.material_index > 65535` is `OutOfCapacity`. `65535` fits.
7. A non-finite camera float (`center_x`, `center_y`, `half_extent_y`, `aspect`, `clear_r`, `clear_g`, `clear_b`, `clear_a`) is `InvalidArgument`.
8. `camera_matrices` failure returns that status. The matrix is a temporary.
9. A non-finite temporary `clip` element is `InvalidArgument`.
10. `sprite_count > instance_capacity` is `OutOfCapacity`.
11. `sprite_count > 0` and `instances == nullptr` is `InvalidArgument`.
12. Sort storage cannot be allocated is `OutOfMemory`. A sprite or camera failure still wins if both would fail.
13. When `sprite_count > 0`, instance scratch cannot be allocated is `OutOfMemory`, including `thread_count == 1`.
14. More than `65536` batches is `OutOfCapacity`. Sequences `0` through `65535` fit.
15. Batch count greater than `draw_capacity` is `OutOfCapacity`. Zero draws with `draw_capacity == 0` succeeds.
16. A positive batch count and `draws == nullptr` is `InvalidArgument`.
17. A non-finite instance field is `InvalidArgument`. The stream is not written on that failure. A direct write checks the matrix products first. The stable-sort path reads the scratch it just evaluated. The products use the stored `cos_angle` and `sin_angle`. `build_commands` does not call sine or cosine for a sprite.
18. `light_count > light_capacity` is `InvalidArgument`.
19. `light_count > 256` is `OutOfCapacity`. The light array is not read.
20. `light_count > 0` and `lights == nullptr` is `InvalidArgument`.
21. Each light, in index order. A bad type, a non-finite field, a non-finite `color * intensity`, a zero directional or spot direction, a point or spot `range` that is not greater than `0`, or a spot angle with `inner_angle < 0` or `outer_angle < inner_angle` is `InvalidArgument`. The second ambient is `InvalidArgument`. The fifth directional is `OutOfCapacity`.
22. When any point or spot light is present, `tiles_x` is `ceil(viewport_width / 128)` and `tiles_y` is `ceil(viewport_height / 128)`. A product that overflows or exceeds `tile_capacity` is `OutOfCapacity`. A positive product and `tiles == nullptr` is `InvalidArgument`. No point or spot light skips this check.

`thread_count > 1` packs keys on `ranges_used` workers over contiguous input spans. The first `sprite_count % ranges_used` spans are one longer than `sprite_count / ranges_used`. Those workers stay on the calling thread and are reused. `thread_count == 1` does not spawn. The same scene at 1 thread and at N threads writes the same command bytes and the same `command_hash`. The hash runs on the calling thread after the joins.

Sprites are ordered by `SpriteKey::operator<`. Equal keys keep input order. The layer, material index, and entity tie-break come from `batch_keys`. When every key shares a pass, a layer, and a pipeline, `lo` is already non-decreasing, and every material index is below 256, the order is a stable counting sort on the material index. If every `angle` compares equal to zero, workers write that order straight into `out.instances` using the stored `cos_angle = 1` and `sin_angle = 0`. The same direct write applies when material indexes stay below 256, pipeline indexes stay below 4, `lo` is non-decreasing, and there are at most 64 `(pass, layer, pipeline)` groups: bins are those groups in key order, then material. Any other angle multiplies the stored pair and is written straight into `out.instances`. Otherwise the caller uses `std::stable_sort` or the counting sort, workers fill scratch in sorted order, and the caller copies it. The key block, the counting-sort temporary, the group counts, and the instance scratch stay on the calling thread and are reused up to the largest size that thread has built. They are freed when the thread exits. The draw and instance arrays are the caller's. A batch is a maximal run of equal sprite-key `hi` words. One draw per run. `pipeline` is `PipelineHandle{pipeline_index, 1}`. `material` is the first sprite's handle. `first_instance` starts at `0`. The sequence is the draw index. Instances use this matrix, then store `-0` as `+0`. `cos(rotation)` and `sin(rotation)` are the stored pair:

```
xx = scale_x * width * cos(rotation)
xy = -scale_y * height * sin(rotation)
tx = x
yx = scale_x * width * sin(rotation)
yy = scale_y * height * cos(rotation)
ty = y
```

Clear color and the clip matrix store `-0` as `+0` too. `stats.sprite_count` is the scene sprite count. `stats.batch_count` is the draw count. Counts are replaced. Capacities are not modified. `lights` and `light_count` are copied from the scene. With no point or spot light, `tile_count`, `tiles_x`, `tiles_y`, and `clipped_lights` are `0` and tile elements are not read. Otherwise the caller thread, after the joins, writes one `LightTile` per screen tile at `ty * tiles_x + tx` (`ty == 0` is the bottom row). A point overlaps a tile when its closed disk of radius `range` touches the tile's closed world box, including the shared edge. A spot also requires its closed outer cone to touch that box. `outer_angle >= π` uses the disk only. The cone sine and cosine are `deterministic_sincos`. Each tile keeps the 16 highest intensities. Equal intensity keeps the lower `tie`, then the lower input index. Stored indices are ascending input order. A point or spot light missing from any tile it overlaps increments `clipped_lights` once, not once per tile. Off-screen lights are not clipped. Ambient and directional lights are not tile entries. A second build of the same scene writes the same bytes and the same hash. One thread and N threads write the same tile bytes and the same hash.

The empty scene is `sprite_count == 0`, `material_count == 0`, and a camera `camera_matrices` accepts: center `(0, 0)`, `half_extent_y == 1`, `aspect == 1`, viewport extent `(1, 1)`, clear `(0, 0, 0, 0)`. It returns `Ok`, no draws, `ranges_used == 0`, and stored `clip[12]` and `clip[13]` are `+0`. A default scene is `InvalidArgument` because `aspect == 0`. Two empty builds hash equal.

## Frame ring description

`include/rf/core/frame_ring_desc.hpp`

```cpp
struct FrameRingDesc
{
    std::uint32_t frames_in_flight;
    std::uint32_t instance_capacity;
};

constexpr std::uint32_t k_frames_in_flight_default = 2;
```

There are no default member initializers. Value-initialization zeroes both fields. The record is trivially copyable and trivially destructible. `k_frames_in_flight_default` is `2`. `init` does not substitute it.

## Frame slot

`include/rf/core/frame_slot.hpp`

```cpp
struct FrameSlot
{
    std::uint64_t epoch;
    BufferHandle instance_buffer;
    std::uint32_t instance_offset;
    std::uint32_t instance_capacity;
};
```

The header includes `buffer_handle.hpp`. There are no default member initializers. Value-initialization zeroes the record, including an empty buffer. The record is trivially copyable and trivially destructible. `instance_offset` and `instance_capacity` are instance counts.

## Frame ring

`include/rf/core/frame_ring.hpp`

```cpp
class FrameRing
{
public:
    FrameRing();
    ~FrameRing();

    FrameRing(const FrameRing&) = delete;
    FrameRing& operator=(const FrameRing&) = delete;

    EStatus init(const FrameRingDesc& desc);
    EStatus select(std::uint64_t epoch, std::uint32_t& slot_index);
    EStatus slot(std::uint32_t index, FrameSlot& out) const;
    EStatus complete_fence(std::uint64_t epoch);
    EStatus destroy(std::uint64_t epoch, const BufferHandle& handle);
    EStatus destroy(std::uint64_t epoch, const TextureHandle& handle);
    EStatus destroy(std::uint64_t epoch, const PipelineHandle& handle);
    EStatus resolve(const BufferHandle& handle) const;
    EStatus resolve(const TextureHandle& handle) const;
    EStatus resolve(const PipelineHandle& handle) const;
};
```

The header includes `frame_slot.hpp` and `EStatus.hpp` and forward-declares `FrameRingDesc`, `BufferHandle`, `TextureHandle`, and `PipelineHandle`. `FrameRing` owns the deletion queue. It is not copyable. The destructor frees that queue and does not throw. A default-constructed ring is not initialized. The ring does not create GPU objects. `instance_buffer` stays `{0, 0}`.

`frames_in_flight` must be `1..4`. `0` and `5` are `InvalidArgument`. Epoch `n` uses slot `n % frames_in_flight`. The first selected epoch is `0`. Later epochs do not skip and do not go backwards. Reselecting the latest epoch returns its slot and does not change it. A slot whose fence is still open cannot be taken by the next epoch: `select` returns `OutOfCapacity` and leaves `slot_index` unchanged. `complete_fence` is the latch that retires queue entries for that epoch. A GPU resource destroyed while that epoch is still open stays live (`resolve` is `Ok`) until the fence signals, then `resolve` is `StaleHandle`. The queue is ordered by ascending epoch. Equal epochs keep insertion order. Handle index is not the order. The same kind, index, generation, and epoch is not queued twice. A second open epoch can queue the same resource again, and `resolve` stays `Ok` until every entry is retired. `TextureHandle`, `BufferHandle`, and `PipelineHandle` are the queued kinds. Generation `0` cannot be destroyed. `init` of an already initialized ring is `InvalidArgument` and leaves it unchanged. On failure, output parameters are unchanged.

`init` checks, in order: `frames_in_flight` outside `1..4` is `InvalidArgument`; `frames_in_flight > 1` and `instance_capacity > uint32_max / (frames_in_flight - 1)` is `InvalidArgument`; already initialized is `InvalidArgument`. On success slot `i` stores offset `i * instance_capacity` and the desc capacity. `instance_capacity == 0` is valid.

## ECS extraction

`SpriteRenderer`, `SceneBinding`, and `ExtractSprites` are registered with `register_component` / `register_system`, then `build`, then `update(dt)`. The headers specialize `ecs::ComponentTraits` and declare the system members directly. `ECS_COMPONENT` is ill-formed inside `namespace rf::ecs`. `ECS_COMPONENT(rf::ecs::SpriteRenderer)` would register the name `"rf::ecs::SpriteRenderer"`. `ECS_SYSTEM` expands to `ecs::EPhase`, which inside `namespace rf::ecs` names `rf::ecs` rather than the ECSFramework namespace. Tests call `register_component` and do not repeat the macros.

### Sprite renderer

`include/rf/ecs/sprite_renderer.hpp`

```cpp
struct SpriteRenderer
{
    float x, y;
    float rotation;
    float scale_x, scale_y;
    float width, height;
    float uv_rect[4];
    float color[4];
    std::uint32_t layer;
    rf::core::MaterialHandle material;
};
```

The header includes `material_handle.hpp` and `<ecs/ComponentTraits.hpp>`. `ComponentTraits<SpriteRenderer>::name()` is `"SpriteRenderer"`. `flags()` is `EComponentFlags::None`. There are no default member initializers. Value-initialization zeroes every field. The header `static_assert`s trivial copy and trivial destruction.

### Scene binding

`include/rf/ecs/scene_binding.hpp`

```cpp
struct SceneBinding
{
    rf::core::RenderScene* scene;
};
```

The header forward-declares `RenderScene`. `ComponentTraits<SceneBinding>::name()` is `"SceneBinding"`. `flags()` is `EComponentFlags::Singleton`. There is no default member initializer. Value-initialization stores a null `scene`. The header `static_assert`s trivial copy and trivial destruction. Store it with `set_singleton` / `singleton` / `singleton_mut`, not on an entity. `singleton<SceneBinding>()` is a declared read: `SceneBinding` is in `ExtractSprites`'s `Reads`. A missing singleton is a null pointer and is not `IsSingleton`.

### Extract sprites

`include/rf/ecs/extract_sprites.hpp`

```cpp
struct ExtractSprites
{
    static constexpr const char* ecs_name = "ExtractSprites";
    static constexpr ::ecs::EPhase phase = ::ecs::EPhase::Late;

    using Reads = ::ecs::Reads<SpriteRenderer, SceneBinding>;
    using Writes = ::ecs::Writes<>;
    using Excludes = ::ecs::Excludes<>;
    using DependsOn = ::ecs::DependsOn<>;

    void update(::ecs::SystemContext& ctx);
};
```

The header includes the two component headers and forward-declares `SystemContext`. `phase` is `EPhase::Late`. `DependsOn` is empty. `update` ignores `ctx.dt()`. It reads `singleton<SceneBinding>()`. A null singleton or a null `scene` pointer writes nothing and returns. Otherwise it calls `extract`. `update` is `void`, so a failure from `extract` does not change the ECS frame status. The scene stays unchanged on that failure.

### Extract

`include/rf/ecs/extract.hpp`

```cpp
rf::core::EStatus extract(::ecs::World& world, rf::core::RenderScene& scene);
```

The header forward-declares `ecs::World` and `RenderScene`. It does not include `<ecs/...>`. `extract` queries every enabled `SpriteRenderer` with `world.query<const SpriteRenderer>()`. A disabled entity stays alive and is not visited. Inside `ExtractSprites::update` that query is the system's declared read. It writes the columns `fill_sprites` would write, including the entity tie-break, and does not build a `SpriteInstance`. Position, size, uv, color, and angle bits are kept, including `-0` and non-finite values. Sine and cosine follow the sprite-column rule. It does not validate materials or finiteness. The calling thread calls `each_chunk` and records one run per callback (column base, the run's entity array, output offset, and length) without reading sprite fields. `ColumnSpan::stride()` is the step the fill uses to index the column. A chunk with a disabled row yields several runs. The entity and column pointers stay valid until the next structural change on that world. The pass records no commands, so workers may read the runs after the walk returns. Workers then write every column for disjoint groups of runs, including sine and cosine. Each worker records whether its output span is ordered by `(entity_index, entity_generation)`. The group count is `min(hardware_concurrency, run count)`. A reported count of 0 is one thread. One group is written on the caller. Angle 0 stores cosine 1 and sine +0. The pair otherwise matches the sprite-column rule. After the workers join, the caller compares the last key of each span with the first key of the next. When every span and every boundary is ordered, the prefix stays. Otherwise it is permuted to the stable-sort order, and the permute moves sine and cosine with the angle. It does not read or write `camera` or the material arrays, and it does not allocate the columns. The run list is reused on the calling thread. A permute temporary may allocate, and it is freed before return.

Checks, in order: a query count greater than `sprite_capacity` is `OutOfCapacity` (capacity `0` rejects a count of `1` before a null column is considered); a query count greater than 0 and a null column, in the `fill_sprites` order, is `InvalidArgument`. On failure the scene is unchanged. An empty query returns `Ok`, sets `sprite_count` to 0, and does not write sprite elements. Success sets `sprite_count` to the query count. Elements at indexes greater than or equal to that count are left unchanged. A caller may call `extract` without `update`. The scene argument is the one that is filled. `command_hash` is not `World::state_hash()`.

## Platform

Namespace `rf::platform`. It is compiled into `Rendering.Backend.OpenGL`, not a fourth CMake target. One public type per header. The headers do not include Win32, X11, or OpenGL. `include/rf/rf.hpp` includes them. X11 is the Linux window. Win32 is the Windows window. Cocoa is not implemented. On Linux the static library links X11.

### Event type

`include/rf/platform/EEventType.hpp`

```cpp
enum class EEventType : std::uint8_t
{
    Close = 1,
    Resize,
    KeyDown,
    KeyUp,
    MouseMove,
    MouseDown,
    MouseUp,
    Text,
};
```

`Close` is 1. Zero is not a named enumerator.

### Mouse button

`include/rf/platform/EMouseButton.hpp`

```cpp
enum class EMouseButton : std::uint8_t
{
    Left = 1,
    Right,
    Middle,
};
```

`Left` is 1, `Right` is 2, `Middle` is 3. Zero is not a named button.

### Key

`include/rf/platform/EKey.hpp`

```cpp
enum class EKey : std::uint16_t
{
    Unknown = 0,
    A = 1,
    // B through Z, Digit0 through Digit9,
    // Left, Right, Up, Down, Escape, Shift, Control, Alt.
};
```

`Unknown` is 0. `A` is 1. Then `B` through `Z`, `Digit0` through `Digit9`, `Left`, `Right`, `Up`, `Down`, `Escape`, `Shift`, `Control`, and `Alt`. `Z` is 26, `Digit0` is 27, `Digit9` is 36, `Left` is 37, `Down` is 40, `Escape` is 41, `Shift` is 42, `Control` is 43, and `Alt` is 44. A left or right modifier is that same enumerator.

### Event

`include/rf/platform/event.hpp`

```cpp
struct Event
{
    EEventType type;
    EKey key;
    EMouseButton button;
    std::uint32_t text_codepoint;
    std::int32_t mouse_x;
    std::int32_t mouse_y;
    std::uint32_t width;
    std::uint32_t height;
};
```

The header includes the three enumerator headers. There are no default member initializers. Value-initialization zeroes every field. The record is trivially copyable and trivially destructible. `mouse_x` and `mouse_y` are client pixels from the top left. `width` and `height` are the client size in pixels. `text_codepoint` is a Unicode scalar. Fields an event does not use are zero.

### Window desc

`include/rf/platform/window_desc.hpp`

```cpp
struct WindowDesc
{
    const char* title;
    std::uint32_t width;
    std::uint32_t height;
    bool visible;
};
```

No default member initializers. Value-initialization is a null title, a zero size, and `visible == false`. The record is trivially copyable and trivially destructible. `title` points at UTF-8. `visible == false` is a hidden window.

### GL context desc

`include/rf/platform/gl_context_desc.hpp`

```cpp
struct GlContextDesc
{
    int major;
    int minor;
    bool core_profile;
    bool debug;
    bool offscreen;
    std::uint32_t offscreen_width;
    std::uint32_t offscreen_height;
};
```

No default member initializers. Value-initialization zeroes every field. The record is trivially copyable and trivially destructible. A context request uses `major == 4`, `minor >= 1`, and `core_profile == true`.

### Window

`include/rf/platform/window.hpp`

```cpp
class Window
{
public:
    Window();
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    Window(Window&& other);
    Window& operator=(Window&& other);

    EStatus create(const WindowDesc& desc);
    EStatus destroy();
    EStatus poll(Event* out, std::uint32_t capacity, std::uint32_t& count);
    EStatus swap();

private:
    struct Native;
    Native* native_ = nullptr;

    EStatus open_native(const WindowDesc& desc);
    void close_native();
    EStatus pump_native();
    EStatus drain_native(Event* out, std::uint32_t capacity, std::uint32_t& count);
};
```

The header includes `EStatus.hpp` and forward-declares `WindowDesc` and `Event`. `EStatus` is `rf::core::EStatus`. `Native` is a private incomplete type defined in the platform `.cpp`. Copy is deleted. Move transfers the native window. A moved-from window is empty. The destructor closes an open window and does not throw. `open_native`, `close_native`, `pump_native`, and `drain_native` are private.

`create` checks, in order. The first failure leaves the window unchanged.

1. `title == nullptr` is `InvalidArgument`.
2. `title` is not UTF-8 is `InvalidArgument`. An empty string is UTF-8.
3. `width == 0`, `height == 0`, `width > 65535`, or `height > 65535` is `InvalidArgument`.
4. The window is already open is `InvalidArgument`.
5. The display cannot be opened, or the native window cannot be created, is `BackendFailure`. Nothing is left open. An allocation failure is `OutOfMemory`.

On success the client size is the requested width and height. `visible == false` leaves the window unmapped on X11 and without `WS_VISIBLE` on Win32. `visible == true` shows it. `create` queues one `Resize` for that client size. A later platform size event that repeats the same size is not queued. A different size is appended. `destroy` then `create` opens again.

`destroy` of a window that is not open is `Ok`. `destroy` of an open window closes it and returns `Ok`. A second `destroy` is `Ok`.

`poll` checks, in order.

1. The window is not open is `InvalidArgument`. `count` is unchanged and `out` is not written.
2. `capacity > 0` and `out == nullptr` is `InvalidArgument`. `count` is unchanged.
3. Otherwise the platform queue is pumped. `poll` writes `min(capacity, queued)` events, sets `count`, and removes those events. Events past `capacity` stay queued. `capacity == 0` writes nothing, sets `count` to 0, and leaves the queue in place. The return is `Ok`.

Growing the queue fails as `OutOfMemory` and leaves `count` unchanged. There is no callback. Order is the queue order. It is not part of `command_hash`.

`KeyDown` and `KeyUp` carry `EKey`. A key outside the set is `Unknown`. A key press that produces a Unicode scalar also appends `Text`. `MouseDown` and `MouseUp` use `Left`, `Middle`, and `Right`. Button 1 is `Left`, button 2 is `Middle`, button 3 is `Right`. The wheel is not an event. `Close` is queued when the user asks the window to close. The window stays open until `destroy`.

`swap` on a window that is not open is `InvalidArgument`. `swap` on an open window is `Unsupported`. There is no GL drawable to present.

Tests that call `create` successfully need a display. On Linux that is `DISPLAY`, including Xvfb. When `DISPLAY` is unset those tests skip, and `create` returns `BackendFailure`.

### GL context

`include/rf/platform/gl_context.hpp`

```cpp
class GlContext
{
public:
    GlContext();
    ~GlContext();

    GlContext(const GlContext&) = delete;
    GlContext& operator=(const GlContext&) = delete;

    GlContext(GlContext&& other);
    GlContext& operator=(GlContext&& other);

    EStatus create(Window* window, const GlContextDesc& desc);
    EStatus make_current();
    EStatus destroy();

private:
    struct Native;
    Native* native_ = nullptr;

    EStatus open_native(const GlContextDesc& desc);
    void close_native();
    EStatus bind_native();
};
```

The header includes `EStatus.hpp` and forward-declares `Window` and `GlContextDesc`. `EStatus` is `rf::core::EStatus`. Copy is deleted. Move transfers the context. A moved-from context is empty. The destructor calls `destroy` and does not throw. `open_native`, `close_native`, and `bind_native` are private.

`create` checks, in order. The first failure leaves the context closed, except an already-open context, which stays open.

1. This context is already open is `InvalidArgument`.
2. `major != 4` or `minor < 1` is `Unsupported`. A request of 4.1, or of 4 with a higher minor, passes. The display is not opened.
3. `core_profile == false` is `Unsupported`. `debug` is not a check. The display is not opened.
4. `offscreen == false` and `window == nullptr` is `InvalidArgument`. The pointer is not dereferenced.
5. `offscreen == true` and (`offscreen_width == 0`, `offscreen_height == 0`, or either extent `> 65535`) is `InvalidArgument`. The window pointer is not read.
6. `offscreen == false` is `Unsupported`. The pointer is not dereferenced. v1 does not create a window drawable and does not adopt a foreign `HWND` or X window. `Window::swap` stays `Unsupported`.
7. Otherwise an offscreen context is opened. The window pointer is not read.

`offscreen == true` ignores the window pointer. Linux opens its own display and creates a GLX pbuffer (`GLX_PBUFFER_BIT`, no mapped window) with `glXCreateContextAttribsARB`. `XOpenDisplay` is retried when the server resets after its last client disconnects. Windows creates a hidden window and a WGL context with `wglCreateContextAttribsARB`. `debug == true` requests a debug context. The display or device cannot be opened, the context cannot be created, the size exceeds the driver limit, the context is not core, or the reported version is below the request: `BackendFailure`. Nothing is left open. An allocation failure is `OutOfMemory`. A higher reported 4.x core version is success. A successful `create` does not leave the new context current.

`make_current` on a context that is not open is `Unsupported`. On an open context it binds that context and returns `Ok`. A second call is `Ok`. A failed bind is `BackendFailure` and leaves the context open. `destroy` on a context that is not open is `Ok`. `destroy` of an open context unbinds it when it is current and returns `Ok`. A second `destroy` is `Ok`.

Tests that create a context need a display. On Linux that is `DISPLAY`, including Xvfb. When `DISPLAY` is unset those tests skip, and `create` returns `BackendFailure`. When a 4.1 core context cannot be created, the success test skips. `LIBGL_ALWAYS_SOFTWARE=1` selects llvmpipe, and the test then requires that name in `GL_RENDERER`.

## Device

One public type per header. `include/rf/rf.hpp` includes these headers. Core does not include OpenGL. `GlDevice` calls the committed loader in `src/gl/generated/`. It does not create a context and it does not call `load_functions`.

### Texture format

`include/rf/core/ETextureFormat.hpp`

```cpp
enum class ETextureFormat : std::uint8_t
{
    Rgba8Unorm = 1,
    Rgba8Srgb,
    Rgba8Normal,
};
```

`Rgba8Unorm` is 1, `Rgba8Srgb` is 2, `Rgba8Normal` is 3. Zero is not a named format. `Rgba8Srgb` is albedo. `Rgba8Normal` is a linear tangent-space normal stored as `GL_RGBA8`. `Rgba8Unorm` is `GL_RGBA8`. `Rgba8Srgb` is `GL_SRGB8_ALPHA8`.

### Texture description

`include/rf/core/texture_desc.hpp`

```cpp
struct TextureDesc
{
    std::uint32_t width;
    std::uint32_t height;
    ETextureFormat format;
};
```

The header includes `ETextureFormat.hpp`. No default member initializers. Value-initialization is a zero size and format `0`. The record is trivially copyable and trivially destructible.

### Texture upload

`include/rf/core/texture_upload.hpp`

```cpp
struct TextureUpload
{
    const std::uint8_t* pixels;
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t stride_bytes;
};
```

No default member initializers. Value-initialization is a null pointer and zeroes. The record is trivially copyable and trivially destructible. A tight row is `width * 4` bytes of `RGBA8`. `stride_bytes` is that row or larger, and a multiple of 4.

### Buffer use

`include/rf/core/EBufferUse.hpp`

```cpp
enum class EBufferUse : std::uint8_t
{
    Vertex = 1,
    Index,
    Uniform,
};
```

`Vertex` is 1, `Index` is 2, `Uniform` is 3. Zero is not a named use. The GL targets are `GL_ARRAY_BUFFER`, `GL_ELEMENT_ARRAY_BUFFER`, and `GL_UNIFORM_BUFFER`. Usage is `GL_DYNAMIC_DRAW`.

### Buffer description

`include/rf/core/buffer_desc.hpp`

```cpp
struct BufferDesc
{
    std::uint32_t size_bytes;
    EBufferUse use;
};
```

The header includes `EBufferUse.hpp`. No default member initializers. Value-initialization is size `0` and use `0`. The record is trivially copyable and trivially destructible.

### Pipeline description

`include/rf/core/pipeline_desc.hpp`

```cpp
struct PipelineDesc
{
    EBlendMode blend;
};
```

The header includes `EBlendMode.hpp`. No default member initializer. Value-initialization is blend `0`. The record is trivially copyable and trivially destructible. Core passes only `EBlendMode`.

### Device

`include/rf/core/device.hpp`

```cpp
class Device
{
public:
    virtual ~Device();

    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    virtual EStatus create_texture(const TextureDesc& desc, TextureHandle& out) = 0;
    virtual EStatus destroy_texture(TextureHandle handle) = 0;
    virtual EStatus upload_texture(TextureHandle handle, const TextureUpload& upload) = 0;

    virtual EStatus create_buffer(const BufferDesc& desc, BufferHandle& out) = 0;
    virtual EStatus destroy_buffer(BufferHandle handle) = 0;
    virtual EStatus write_buffer(
        BufferHandle handle,
        std::uint32_t offset,
        const void* data,
        std::uint32_t size) = 0;

    virtual EStatus create_pipeline(const PipelineDesc& desc, PipelineHandle& out) = 0;
    virtual EStatus destroy_pipeline(PipelineHandle handle) = 0;

    virtual EStatus submit(const CommandStream& stream) = 0;

protected:
    Device() = default;
};
```

The header includes `EStatus.hpp` and the three GPU handle headers. It forward-declares `TextureDesc`, `TextureUpload`, `BufferDesc`, `PipelineDesc`, and `CommandStream`. Copy is deleted. `~Device` is defined in a Core `.cpp`. No `dynamic_cast`. No RTTI. Core tests do not subclass `Device`.

`submit` is the seam for a clear, camera uniforms, and one instanced draw per `DrawSprites`. `GlDevice::submit` writes the clear into the framebuffer the caller has bound, then draws when `draw_count > 0`. The checks are in the `GlDevice` section.

### GL device description

`include/rf/gl/gl_device_desc.hpp`

```cpp
struct GlDeviceDesc
{
    std::uint32_t frames_in_flight;
    std::uint32_t instance_capacity;
    std::uint32_t texture_capacity;
    std::uint32_t buffer_capacity;
    std::uint32_t pipeline_capacity;
};
```

No default member initializers. Value-initialization zeroes every field. The record is trivially copyable and trivially destructible. `frames_in_flight` and `instance_capacity` initialize the owned `FrameRing`. The other fields are handle-table capacities. Capacity `0` issues no handle of that kind.

### GL device

`include/rf/gl/gl_device.hpp`

```cpp
class GlDevice : public rf::core::Device
{
public:
    GlDevice();
    ~GlDevice() override;

    GlDevice(const GlDevice&) = delete;
    GlDevice& operator=(const GlDevice&) = delete;

    rf::core::EStatus init(const GlDeviceDesc& desc);
    rf::core::EStatus begin_frame(std::uint64_t epoch);
    rf::core::EStatus end_frame(std::uint64_t epoch);

    rf::core::EStatus create_texture(const rf::core::TextureDesc& desc,
                                     rf::core::TextureHandle& out) override;
    rf::core::EStatus destroy_texture(rf::core::TextureHandle handle) override;
    rf::core::EStatus upload_texture(rf::core::TextureHandle handle,
                                     const rf::core::TextureUpload& upload) override;

    rf::core::EStatus create_buffer(const rf::core::BufferDesc& desc,
                                    rf::core::BufferHandle& out) override;
    rf::core::EStatus destroy_buffer(rf::core::BufferHandle handle) override;
    rf::core::EStatus write_buffer(rf::core::BufferHandle handle,
                                   std::uint32_t offset,
                                   const void* data,
                                   std::uint32_t size) override;

    rf::core::EStatus create_pipeline(const rf::core::PipelineDesc& desc,
                                      rf::core::PipelineHandle& out) override;
    rf::core::EStatus create_pipeline(const rf::core::PipelineDesc& desc,
                                      const char* vertex_source,
                                      const char* fragment_source,
                                      rf::core::PipelineHandle& out);
    rf::core::EStatus destroy_pipeline(rf::core::PipelineHandle handle) override;

    rf::core::EStatus submit(const rf::core::CommandStream& stream) override;

    rf::core::EStatus texture_name(rf::core::TextureHandle handle, std::uint32_t& out) const;
    rf::core::EStatus buffer_name(rf::core::BufferHandle handle, std::uint32_t& out) const;
    rf::core::EStatus pipeline_name(rf::core::PipelineHandle handle, std::uint32_t& out) const;
    rf::core::EStatus pipeline_blend(rf::core::PipelineHandle handle,
                                     rf::core::EBlendMode& out) const;

    const rf::core::FrameRing& frame_ring() const;
};
```

The header includes `device.hpp`, `frame_ring.hpp`, and `EBlendMode.hpp`, and forward-declares `GlDeviceDesc`. Namespace `rf::gl`. Copy is deleted. A default device is not initialized. The destructor frees the tables and deletes any GL name still held, including names waiting on the frame-ring queue. If it holds no GL name, it does not call GL. It does not throw.

Handles follow the Core rule. Generation `0` is never issued. The first live generation is `1`. Destroy bumps the generation and skips `0` on wrap. The next create reuses the most recently destroyed index. Index `0` is a valid slot. On failure, output handles and queried values are unchanged.

`init` checks, in order: `frames_in_flight` outside `1..4` is `InvalidArgument`; `frames_in_flight > 1` and `instance_capacity > uint32_max / (frames_in_flight - 1)` is `InvalidArgument`; already initialized is `InvalidArgument`; a table allocation fails is `OutOfMemory`. Capacity `0` allocates nothing. The owned ring is then initialized. A ring failure frees the tables and leaves the device uninitialized. On success no epoch is open.

`begin_frame` on an uninitialized device is `InvalidArgument`. Otherwise the owned ring selects that epoch. A newly opened fence is recorded. Reselecting an open epoch is `Ok` and does not record a second fence. Reselecting the newest epoch after `end_frame` closed it is `Ok` and does not open a fence.

`end_frame` on an uninitialized device is `InvalidArgument`. Otherwise the ring completes that fence. On failure no GL name is deleted. On success the epoch is no longer open, and every queued GL name whose `frame_ring().resolve` is now `StaleHandle` is deleted. A second `end_frame` on an already closed fence is `Ok`.

`create_texture` checks, in order. A failed attempt deletes any GL name it created. `out` is unchanged.

1. Not initialized is `InvalidArgument`.
2. `width == 0` or `height == 0` is `InvalidArgument`.
3. A format other than the three named values is `InvalidArgument`.
4. A full table is `OutOfCapacity`.
5. A null loader pointer this call needs is `BackendFailure`.
6. `width` or `height` greater than `GL_MAX_TEXTURE_SIZE` is `InvalidArgument`. A query failure is `BackendFailure`.
7. `glGenTextures` or `glTexImage2D` fails is `BackendFailure`.

On success the texture is `GL_TEXTURE_2D` with no pixels. Filters are `GL_NEAREST`. Wrap is `GL_CLAMP_TO_EDGE`. The previous `GL_TEXTURE_BINDING_2D` is restored. The GL name is non-zero.

`upload_texture` checks, in order. A failure leaves the handle live. A check that does not call GL leaves texels unchanged.

1. Not initialized is `InvalidArgument`.
2. A stale handle is `StaleHandle`.
3. `pixels == nullptr` is `InvalidArgument`.
4. `width` or `height` differs from the texture is `InvalidArgument`.
5. `stride_bytes` smaller than `width * 4`, not a multiple of 4, or a row length that does not fit in `GLint`, is `InvalidArgument`. An overflowing byte size is `InvalidArgument`.
6. A null loader pointer is `BackendFailure`.
7. `glTexSubImage2D` fails is `BackendFailure`.

On success every texel is replaced. `GL_UNPACK_ALIGNMENT` is 1 for the call and then restored. `GL_UNPACK_ROW_LENGTH` is `stride_bytes / 4` and then restored.

`create_buffer` checks, in order. `out` is unchanged on failure.

1. Not initialized is `InvalidArgument`.
2. `size_bytes == 0` is `InvalidArgument`.
3. A use other than the three named values is `InvalidArgument`.
4. A full table is `OutOfCapacity`.
5. A null loader pointer is `BackendFailure`.
6. `glGenBuffers` or `glBufferData` fails is `BackendFailure`. The name is deleted.

Storage is allocated with a null data pointer. The previous binding for that target is restored.

`write_buffer` checks, in order. A failure leaves the handle live. A check that does not call GL leaves bytes unchanged.

1. Not initialized is `InvalidArgument`.
2. A stale handle is `StaleHandle`.
3. `offset` greater than `size_bytes`, or `size` greater than `size_bytes - offset`, is `InvalidArgument`.
4. `size > 0` and `data == nullptr` is `InvalidArgument`.
5. `size == 0` is `Ok`. `data` is not read. GL is not called.
6. A null loader pointer is `BackendFailure`.
7. `glBufferSubData` fails is `BackendFailure`.

`create_pipeline(desc, out)` compiles the builtin vertex and fragment source. `create_pipeline(desc, vertex_source, fragment_source, out)` compiles those strings. The builtin strings are non-null. Both check, in order. On failure `out` is unchanged and every shader and program name from that attempt is deleted.

1. Not initialized is `InvalidArgument`.
2. A blend other than `Opaque`, `Alpha`, or `Premultiplied` is `InvalidArgument`. No shader is created.
3. A null source pointer is `InvalidArgument`. No shader is created.
4. A full table is `OutOfCapacity`. No shader is created.
5. A null loader pointer is `BackendFailure`.
6. A shader name of 0, a compile failure, a program name of 0, or a link failure is `BackendFailure`.

On success the GL name is a program object. The shaders are detached and deleted. The program stays. The blend is stored and `glBlendFunc` is not called at create. The builtin source is a 4.1 core forward shader: a center-pivot y-up unit quad, one instanced triangle strip, albedo on unit 0, normal on unit 1. An empty albedo samples a device-owned white texel. A missing normal is rejected by `submit`. Lighting is Lambertian in linear color for ambient, directional, point, and spot lights. `direction` is the direction light travels. At most one ambient and 4 directional lights. With `tile_count == 0` the shader loops at most 16 point or spot lights. With a tile grid the fragment shades the lights stored for its screen tile, at most 16, from an `RGBA32F` texture. The scene may hold 256 lights. The pipeline blend selects opaque, straight alpha, or premultiplied at the draw. A linear framebuffer is sRGB-encoded in the shader. An sRGB framebuffer is written linear with `GL_FRAMEBUFFER_SRGB`. All three blends use that source.

`destroy_texture`, `destroy_buffer`, and `destroy_pipeline` check, in order.

1. Not initialized is `InvalidArgument`.
2. A stale handle is `StaleHandle`. A second destroy of the same pair is `StaleHandle`.
3. An open frame fence exists. The pair is queued on the owned ring for the newest open epoch. The GL name stays allocated. The handle slot is then retired, so a later device call with that pair is `StaleHandle`, while `frame_ring().resolve` on that pair stays `Ok` until that fence completes. The queue cannot grow is `OutOfMemory` and the handle stays live.
4. No frame fence is open. The GL name is deleted, then the slot is retired. A delete error is `BackendFailure` and the handle stays live.

`end_frame` deletes a queued name only once `resolve` for that pair is `StaleHandle`. Completing an older epoch does not delete a name queued on a newer open epoch.

`texture_name`, `buffer_name`, `pipeline_name`, and `pipeline_blend` return `InvalidArgument` when the device is not initialized and `StaleHandle` for a stale handle, leaving `out` unchanged. A name query after `destroy_*` is `StaleHandle` even while the queued GL name still exists. `frame_ring` returns the owned ring. Before `init` that ring is not initialized.

`submit` checks, in order. It does not modify the stream, so `command_hash` is unchanged. It does not call `begin_frame` or `end_frame`.

1. Not initialized is `InvalidArgument`. The stream is not read. GL is not called.
2. A non-finite clear channel, in the order `clear_r`, `clear_g`, `clear_b`, `clear_a`, is `InvalidArgument`. GL is not called.
3. `draw_count > 0` checks the shaded draw before GL. A null `draws`, a zero viewport, a non-finite clip element, a bad light, a null material or instance pointer, or a draw range that does not fit is `InvalidArgument`. A second ambient is `InvalidArgument`. A fifth directional is `OutOfCapacity`. More than 256 lights is `OutOfCapacity`. With `tile_count == 0`, a seventeenth point or spot is `OutOfCapacity`. With `tile_count > 0`, the grid must match the viewport, each tile holds at most 16 point or spot indices, and the flat 16-light cap is not applied. A material handle whose generation is not `1`, a texture that is not live, or a pipeline that is not live is `StaleHandle`. `normal.generation == 0` is `InvalidArgument`. No open frame is `InvalidArgument`. `instance_count` above the device capacity is `OutOfCapacity`. The tile texture is created before the clear. `draw_count == 0` does not read those fields.
4. A null loader pointer this call needs is `BackendFailure`. GL is not called.
5. Creating the quad or the white albedo fails as `BackendFailure` and leaves the framebuffer unchanged. The instance ring is created on the first write of a segment.
6. The clear runs. A GL failure is `BackendFailure`.
7. A non-finite field in `[0, instance_count)` is `InvalidArgument`. The clear and the tile texture may already be stored. There is no draw, no fence, and the ring is not advanced.
8. Each draw then runs. A GL failure is `BackendFailure`. The clear may already be stored. `submit` does not modify the stream.

When `instance_count > 0`, every instance in `[0, instance_count)` is copied into the next of three buffers. A non-finite field in that prefix unmaps, does not draw, does not fence, does not advance the ring, and returns `InvalidArgument`. The clear and the tile texture may already be stored. A buffer is allocated on first use and replaced only when a later write is larger. The write is `glMapBufferRange` (`GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_UNSYNCHRONIZED_BIT`) after `glClientWaitSync` on that buffer's own fence. The buffer is fenced after the draws. There is no per-frame orphan and no `glBufferSubData`. `instance_count == 0` does not touch the ring. Uniform locations are cached per pipeline. Shared uniforms are set when the program changes, and a same-sized tile texture is updated with `glTexSubImage2D`. A draw whose `instance_count` is 0 issues no `glDrawArraysInstanced`. Every other draw is one instanced draw. `instance_count` above the device capacity is `OutOfCapacity` and does not upload. `instance_count` equal to that capacity writes the whole buffer.

A return before any GL call leaves the bound framebuffer unchanged and does not drain `glGetError`. On success the flag is clear. The clear target is the draw framebuffer the caller bound. Scissor, dither, and `GL_FRAMEBUFFER_SRGB` are disabled for the clear, the color mask is set to all true, and those four are restored. An 8-bit channel is `round(clamp(c, 0, 1) * 255)` with ties to even. `-0` stores `0`. Draw and read buffers are left aimed at the cleared buffer: `GL_COLOR_ATTACHMENT0` for a framebuffer object, otherwise `GL_BACK` when `GL_DOUBLEBUFFER` is true and `GL_FRONT` when it is not. `glClear` uses the color bit only. The committed clear golden is exact on any renderer; the 1-level shaded tolerance does not apply.

A call that invokes GL drains `glGetError` before that work and again before it returns. `Ok` and `BackendFailure` from that work leave the flag clear. A return before any GL call does not drain the flag. `glGetError` after each `Ok` is `GL_NO_ERROR`.

## GL loader

Not a public header. `include/rf/rf.hpp` does not include it. The committed sources are `src/gl/generated/gl_functions.hpp` and `src/gl/generated/gl_functions.cpp`, in namespace `rf::gl`. `tools/gen_gl_loader.py` writes them from the pinned Khronos files `tools/khronos/gl.xml`, `glx.xml`, and `wgl.xml`. `tools/gl_loader.lock` records each file's URL and SHA-256. Configure and build do not run the script and do not download the registry.

The loaded set is every OpenGL 4.1 core command, plus `glXCreateContextAttribsARB` on Linux and `wglCreateContextAttribsARB` on Windows. `glCreateShader` is one of them. A 4.3 command such as `glDispatchCompute` is not declared. `k_gl_function_count` is the count for this platform.

```cpp
using ProcAddress = void* (*)(const char* name);

EStatus load_functions();
EStatus load_functions(ProcAddress get_proc);
```

`EStatus` is `rf::core::EStatus`. The pointers start null. `load_functions` does not throw. On failure the pointers are unchanged.

`load_functions()` with no current context is `Unsupported`. It does not query entry points. Linux uses `glXGetProcAddress`. Windows uses `wglGetProcAddress`, then `GetProcAddress` on `opengl32.dll` when the WGL query is null or a sentinel `1`, `2`, `3`, or `-1`.

`load_functions(get_proc)` checks, in order: a null `get_proc` is `InvalidArgument`; the first missing name, queried in ascending order, is `Unsupported` and later names are not queried. On success every required pointer is stored. A later failure leaves the previous pointers in place.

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

## Performance harness

Not a public header. `rf_perf` is a separate executable (`RF_BUILD_PERF`, default ON). It reports a best-case scene and a realistic scene. `--scene` selects one; the default is both. The scenes, the sample counts, the median and p95, and the `command_hash` check are in the Performance section of `docs/design.md`. How to run it is in `README.md`. The libraries still do not read `std::chrono`. CPU times are the numbers to compare. A llvmpipe submit time is not the GPU budget.
