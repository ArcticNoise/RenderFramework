---
name: render-framework
description: Public API of the rf render framework. Read this before including headers under include/rf. Update it in the same change as any API or behavior change.
---

# Render framework

C++20 static libraries. Namespace root `rf`. Public headers are only under `include/rf/`. The umbrella is `include/rf/rf.hpp`.

This document matches the `rf` headers. Lights and the backend are specified in `docs/design.md` and are not in the `rf` headers yet. Status, the four handle types, the material and sprite scene storage, the camera matrix, the sort keys, the command build, the frame ring, and ECS extraction below are. `include/rf/rf.hpp` includes `extract.hpp`. It does not include `sprite_renderer.hpp`, `scene_binding.hpp`, or `extract_sprites.hpp`, because those include `<ecs/...>`. Include `extract_sprites.hpp` from a translation unit that links `Rendering.ECS`. The ECS calls match the pinned submodule headers: `ecs::Entity` (`index`, `generation`, `is_null()` when `index == 0`), `SystemContext` (`world()`, `dt()`, `frame()`, `each`, `create` / `destroy` / `add` / `remove`), `set_singleton` / `singleton` (`const T*`), `Reads` / `Writes`, `EPhase` (`Early`, `Update`, `Late`), `Result` / `EStatus`, and `World::state_hash()`.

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

The caller owns the arrays. A default scene is a zero camera, null arrays, and zero counts. `camera` is value-initialized. `RenderScene` is trivially copyable and trivially destructible. Neither function allocates, and neither reads or writes `camera`. On failure, the count, the destination prefix, and `handles` are unchanged. The source range and the destination prefix must not overlap.

`fill_materials` checks in order: a null `source` when `count > 0` is `InvalidArgument`; any `normal.generation == 0` is `InvalidArgument`; `count > material_capacity` is `OutOfCapacity`; a null `materials` or a null `handles` when `count > 0` is `InvalidArgument`. On success it copies each desc into `materials[i]`, writes `MaterialHandle{i, 1}`, and sets `material_count = count`. An empty albedo is allowed. Count `0` sets `material_count` to `0` and does not read `source` or `handles`.

`fill_sprites` checks in order: `count > sprite_capacity` is `OutOfCapacity` (capacity `0` rejects a count of `1` before a null source is considered); a null `source` or a null `sprites` when `count > 0` is `InvalidArgument`. On success it assigns each sprite into `sprites[i]` and sets `sprite_count = count`. The copy keeps `-0` and does not reject non-finite floats. Count `0` sets `sprite_count` to `0` and does not read or write sprite elements. The write starts at index `0`.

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
    float normal_scale;
    float pad0;
    float pad1;
    float pad2;
    float pad3;
    float pad4;
};
```

There are no default member initializers. Value-initialization zeroes the record. The record is trivially copyable and trivially destructible. It is 20 floats, 80 bytes. `normal_scale` written by `build_commands` is `+1`. Each pad it writes is `+0`.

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

    std::uint64_t command_hash() const;
};
```

The header includes `camera_matrices.hpp` and `build_stats.hpp` and forward-declares `DrawSpritesCommand` and `GpuSpriteInstance`. There are no default member initializers. Value-initialization zeroes every field. The record is trivially copyable and trivially destructible. `command_hash` reads the stream. It does not build one and it does not allocate. `draw_count == 0` does not read `draws`. `instance_count == 0` does not read `instances`.

`command_hash` is FNV-1a 64. Offset basis `14695981039346656037`. Prime `1099511628211`. `-0` becomes `+0` as a float is appended. Every other float is its IEEE-754 bits. Integers are little-endian. The type byte is not padded.

1. `u32` `stats.sprite_count`, `u32` `stats.batch_count`, `u32` `stats.clipped_lights`.
2. `u32` command count, which is `2 + draw_count`.
3. `u8` `ECommandType::Clear`, then `clear_r`, `clear_g`, `clear_b`, `clear_a`.
4. `u8` `ECommandType::SetCamera`, then `camera.clip[0]` through `camera.clip[15]`.
5. Each draw: `u8` `ECommandType::DrawSprites`, then `sort_key.value` as `u64`, `pipeline.index`, `pipeline.generation`, `material.index`, `material.generation`, `first_instance`, `instance_count`.
6. `u32` `instance_count`, then each instance field in declaration order.

`ranges_used`, the capacities, and the pointers are not hashed.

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
3. `sprite_count > 0` and `sprites == nullptr` is `InvalidArgument`.
4. `material_count > material_capacity` is `InvalidArgument`.
5. `material_count > 0` and `materials == nullptr` is `InvalidArgument`.
6. For each sprite: a non-finite float (`x`, `y`, `rotation`, `scale_x`, `scale_y`, `width`, `height`, `uv_rect[0..3]`, `color[0..3]`) is `InvalidArgument`; `material.index >= material_count` or `material.generation != 1` is `StaleHandle`; the material blend selects pipeline `0` (`Opaque`), `1` (`Alpha`), or `2` (`Premultiplied`); `sprite_key` then rejects a bad blend or `layer > 255` with `InvalidArgument`; `material.index > 65535` is `OutOfCapacity`. `65535` fits.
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
17. A non-finite instance field, read from scratch in sorted order, is `InvalidArgument`. The stream is not written on that failure.

`thread_count > 1` starts `ranges_used` threads after the caller has packed keys and sorted. Span `i` is a contiguous sorted interval: the first `sprite_count % ranges_used` spans are one longer than `sprite_count / ranges_used`, and the rest take the quotient. A worker writes scratch slots for its sorted positions only. The caller joins in ascending index, checks the scratch, and copies it into the stream in that order. `thread_count == 1` does not spawn and fills the same scratch on the caller. The same scene at 1 thread and at N threads writes the same command bytes and the same `command_hash`. The hash runs on the calling thread after the joins.

Sprites are ordered by `SpriteKey::operator<`. Equal keys keep input order. When every key shares a pass, a layer, and a pipeline, `lo` is already non-decreasing, and every material index is below 256, the order is a stable counting sort on the material index. Otherwise it is `std::stable_sort`. The key block, the counting-sort temporary, and the instance scratch stay on the calling thread and are reused up to the largest size that thread has built. They are freed when the thread exits. The draw and instance arrays are the caller's. A batch is a maximal run of equal sprite-key `hi` words. One draw per run. `pipeline` is `PipelineHandle{pipeline_index, 1}`. `material` is the first sprite's handle. `first_instance` starts at `0`. The sequence is the draw index. Instances use this matrix, then store `-0` as `+0`:

```
xx = scale_x * width * cos(rotation)
xy = -scale_y * height * sin(rotation)
tx = x
yx = scale_x * width * sin(rotation)
yy = scale_y * height * cos(rotation)
ty = y
```

Clear color and the clip matrix store `-0` as `+0` too. `stats.sprite_count` is the scene sprite count. `stats.batch_count` is the draw count. `stats.clipped_lights` is `0`. Counts are replaced. Capacities are not modified. A second build of the same scene writes the same bytes and the same hash.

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

The header forward-declares `ecs::World` and `RenderScene`. It does not include `<ecs/...>`. `extract` queries every live `SpriteRenderer` with `world.query<const SpriteRenderer>()`. Inside `ExtractSprites::update` that query is the system's declared read. It copies each component field onto the same `SpriteInstance` field and copies `entity.index` then `entity.generation` into the tie-break. The copy keeps float bits, including `-0` and non-finite values. It does not validate materials or finiteness. It writes `scene.sprites` from index 0 and orders that prefix by `(entity_index, entity_generation)` on the calling thread. A prefix that is already in that order stays. Any other prefix uses `std::stable_sort`. It does not read or write `camera` or the material arrays, and it does not allocate the sprite array. `std::stable_sort` may allocate a temporary when it runs, and frees it before return.

Checks, in order: a live count greater than `sprite_capacity` is `OutOfCapacity` (capacity `0` rejects a count of `1` before a null `sprites` pointer is considered); a live count greater than 0 and `sprites == nullptr` is `InvalidArgument`. On failure the scene is unchanged. An empty query returns `Ok`, sets `sprite_count` to 0, and does not write sprite elements. Success sets `sprite_count` to the live count. Elements at indexes greater than or equal to that count are left unchanged. A caller may call `extract` without `update`. The scene argument is the one that is filled. `command_hash` is not `World::state_hash()`.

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
