# Design

Architecture for review. Types and signatures only. The skill lists the headers that exist. Everything else in this file is still a contract.

The framework draws 2D sprites that carry an albedo texture and a normal map, lit in real time. It is C++20. The graphics API is OpenGL 4.1 core. The backend seam is narrow so a Vulkan backend can be added later without changing Core.

## Modules

```
Rendering.ECS  -->  Rendering.Core
Rendering.ECS  -->  ECSFramework (third_party/ECSFramework)
Rendering.Backend.OpenGL  -->  Rendering.Core
```

| Target | Namespace | Responsibility |
| --- | --- | --- |
| `Rendering.Core` | `rf`, `rf::core` | `RenderScene`, cameras, materials, lights, GPU resource handles, sort keys, batching, the command stream, frame lifetime, `command_hash`. No OpenGL types. No ECS types. |
| `Rendering.ECS` | `rf::ecs` | Components, the Late-phase system, and extraction from an ECSFramework `World` into a `RenderScene`. |
| `Rendering.Backend.OpenGL` | `rf::gl`, `rf::platform` | The OpenGL device that consumes a `CommandStream`, the GL function loader, and the platform layer (window, events, input, GL context). |

`rf::platform` is not its own CMake target. It is compiled into `Rendering.Backend.OpenGL`. It moves to a separate target only when a second backend needs the same window code. Public headers under `include/rf/platform/` do not include Win32, X11, or OpenGL headers. On Linux the backend links `libX11` and `libGL`. On Windows it links `user32`, `gdi32`, and `opengl32`.

Core does not include `src/gl` or `<ecs/...>`. The ECS module does not include OpenGL. The backend does not include `<ecs/...>`.

ECSFramework is a git submodule at `third_party/ECSFramework`, pin `5a3c92a2fe10d609532456c2f3bb6b3c86c5eb42`. CMake always consumes it with `add_subdirectory(third_party/ECSFramework)` and links `Rendering.ECS` to the alias `ECSFramework::ECSFramework`. That project's default artifact is a static library (`ECS_BUILD_SHARED` off). Configure fails when the checkout is absent.

## Determinism contract

This is a hard requirement, not a quality goal.

Given the same `RenderScene` bytes (and, on the ECS path, the same ECSFramework `World` contents), `build_commands` produces:

- the same command list, in the same order
- the same sort keys
- the same batches
- the same `command_hash`

That result does not depend on:

- `BuildDesc::thread_count`
- allocation addresses or allocator identity
- iteration order of `std::unordered_map` or `std::unordered_set` (those containers are not used to produce output)
- pointer values used as order
- the clock, `std::chrono`, frame time, or how long a worker ran

Sorts are stable. The general path is `std::stable_sort`. A stable counting sort may replace it when that order is the same. The key already contains a total tie-break, so equal keys are the only case stability decides. Stable order stays so a missing tie-break cannot become a heisenbug.

Core does not reduce floating-point values across threads. The calling thread sorts before any instance is written. When `thread_count` is greater than 1, workers then write disjoint, pre-sized slots and are joined in ascending index, which is also ascending sorted-output range. The caller writes the draws, builds the light grid, and hashes after that fill. `thread_count == 1` fills those slots on the caller and does not spawn.

`command_hash` is that calling-thread hash of the command stream. The test `CommandBuild.one_thread_matches_n_threads` (see `PLAN.md`) builds one scene at 1 thread and at N threads and compares both the hash and the command bytes. A debug counter `BuildStats::ranges_used` must equal `min(thread_count, sprite_count)` when `sprite_count > 0`, and must equal `0` when `sprite_count == 0`, so an implementation that ignores `thread_count` fails. `ranges_used` is not an input to `command_hash`. Hashing it would make the hash depend on `thread_count`, which this contract forbids. The 1-vs-N test compares `ranges_used` on its own.

`ecs::World::state_hash()` returns `std::uint64_t` and is a different oracle. Its contract is: the same public API call sequence, the same registered names, the same `ecs::WorldConfig` except `thread_count`, and the same `dt` sequence produce a bit-identical simulation, and `state_hash()` compares 1 thread vs N. The value covers each live entity (`index`, `generation`, component ids, component bytes) and each present singleton (id and bytes). Index `0` is the null hole and is not included. It is not a general byte hasher, and it does not hash the command stream. `command_hash` does not call it. A world-level test still compares `state_hash()` when the thing that changed is the world. A command-stream test compares `command_hash`. Equal means equal. Not "approximately equal".

GPU pixels are not part of the contract. Golden images use a tolerance and, on Linux, llvmpipe. Two GPUs may disagree by a few ulps. Two command hashes may not.

Floats that enter the hash are canonicalized on the calling thread:

- non-finite values (`NaN`, infinities) make `build_commands` return `EStatus::InvalidArgument` and leave the stream unchanged
- `-0` is stored as `+0` before hashing, so the sign bit does not fork the hash
- every other value is the IEEE-754 bits, little-endian

The hash is FNV-1a 64. Offset basis `14695981039346656037`. Prime `1099511628211`. The byte layout is fixed:

1. `u32` sprite count, `u32` batch count, `u32` clipped light count
2. `u32` command count
3. For each command, in order: `u8` `ECommandType`, then the payload fields listed under that command, each integer little-endian, each float canonical
4. `u32` instance count, then each `GpuSpriteInstance` in batch order, field by field, in the order the struct declares them

`ranges_used` is not in that layout. The capacities, the stream pointers, `viewport_*`, `material_count`, and `light_count` are not either.

The libraries are compiled without `-ffast-math` and without `/fp:fast`. MSVC builds set `/fp:precise` and do not set `/fp:contract`. gcc and clang set `-ffp-contract=off`. A fused multiply-add is a different rounding from a multiply followed by an add, so contraction would fork `command_hash`. Orthographic matrix math is a straight-line function on the calling thread, not a parallel reduction, so the compiler is not invited to reassociate a sum.

`build_commands` does not consult `std::thread::hardware_concurrency`. The caller passes `BuildDesc::thread_count`. Thread count `0` is `rf::core::EStatus::InvalidArgument`. ECS `WorldConfig::thread_count` is a different field: `0` means hardware concurrency, with a minimum of 1, and that field is the one `state_hash()` ignores.

## Error status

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

Functions that can fail return `rf::core::EStatus`. They do not throw. On failure, output parameters are left unchanged.

`ecs::EStatus` (`include/ecs/EStatus.hpp`) is a different enumeration: `Ok`, `InvalidEntity`, `InvalidComponent`, `InvalidSystem`, `AlreadyExists`, `NotFound`, `CapacityExceeded`, `CycleDetected`, `AccessConflict`, `DuplicateRegistration`, `NotSingleton`, `IsSingleton`, `WorldNotBuilt`, `Internal`. A stale `ecs::Entity` is `InvalidEntity`, not `StaleHandle`. A full entity pool is `CapacityExceeded`, not `OutOfCapacity`. `World::build()` and `World::update()` return `ecs::EStatus`. A `DependsOn` cycle is `CycleDetected`, and `last_error()` is the path. `rf::core::EStatus` does not grow a cycle enumerator, and this framework does not translate the ECS status into one.

## Handles

`include/rf/core/texture_handle.hpp`, and the same shape for buffers, materials, and pipelines (`buffer_handle.hpp`, `material_handle.hpp`, `pipeline_handle.hpp`).

```cpp
struct TextureHandle
{
    std::uint32_t index = 0;
    std::uint32_t generation = 0;

    constexpr bool operator==(const TextureHandle& other) const;
    constexpr bool operator<(const TextureHandle& other) const;
};
```

`operator<` compares `index`, then `generation`. It does not look at addresses. A default-constructed handle is `{0, 0}`.

Generation `0` is never issued and means the handle is empty. The first live generation is `1`. Destroy bumps the generation. A later use of the old pair returns `EStatus::StaleHandle`. Index `0` is a valid slot. A bump that would wrap the generation to `0` stores `1` instead, so an empty pair stays unequal to every issued pair.

The CPU-side slot table that issues those pairs is a test double, not a public type and not a device. `create` returns `Ok` and writes a live pair. Capacity `0` has no live pair. `create` on a full table returns `OutOfCapacity` and leaves the output unchanged. The live count is `0`, `1`, or many. `destroy` of the live pair returns `Ok`. The next `create` reuses the most recently destroyed index and the bumped generation. `destroy` or `resolve` of a generation-`0` pair, an index outside the table, a mismatched generation, or an already destroyed pair returns `StaleHandle`.

`MaterialHandle` names a Core material, which is CPU data. `TextureHandle`, `BufferHandle`, and `PipelineHandle` name GPU objects owned by the device.

## Materials, sprites, lights, camera

### Material

`include/rf/core/EBlendMode.hpp`

```cpp
enum class EBlendMode : std::uint8_t
{
    Opaque = 1,
    Alpha,
    Premultiplied,
};
```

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

`alpha_cutoff` is `0` when cutout is off. A default desc has an empty albedo, an empty normal, `Opaque`, and `alpha_cutoff == 0`. That default is not a valid material: the normal is missing. A material is the desc stored in the caller-owned scene array plus the `MaterialHandle` that `fill_materials` writes. Sprites reference that handle. They do not copy the texture handles.

A missing normal (`generation == 0`) is rejected with `EStatus::InvalidArgument` by `fill_materials`. Index `0` with generation `1` is a present normal. An empty albedo is allowed. The open-questions section records the alternative for a missing normal.

### Sprite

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

A default sprite is zeroed, including an empty material handle and tie-break `{0, 0}`. The pivot is the center. `width` and `height` are the size in world units before scale. `rotation` is radians, counterclockwise, y-up. `uv_rect` is `u0, v0, u1, v1`. `color` is a linear RGBA multiplier. `entity_index` and `entity_generation` are the tie-break. Both are `0` when the sprite did not come from an entity. That pair is `ecs::kNullEntity`. A live entity can also have generation `0` on its first life, and its index is never `0`, so generation `0` alone is not an empty entity. Core does not know what an entity is beyond those two integers.

`SpriteInstance` is the record `fill_sprites` reads and `sprite_key` packs. The scene does not store an array of them.

### Sprite columns

The scene stores one caller-owned array per hot group. Each array has `sprite_capacity` elements. The pivot is the center and is not stored. The pipeline index is not stored. `build_commands` still derives it from the material blend.

`include/rf/core/sprite_position.hpp`

```cpp
struct SpritePosition
{
    float x;
    float y;
};
```

`include/rf/core/sprite_size.hpp`

```cpp
struct SpriteSize
{
    float scale_x;
    float scale_y;
    float width;
    float height;
};
```

`include/rf/core/sprite_rotation.hpp`

```cpp
struct SpriteRotation
{
    float angle;
    float cos_angle;
    float sin_angle;
};
```

`include/rf/core/sprite_uv.hpp`

```cpp
struct SpriteUv
{
    float u0;
    float v0;
    float u1;
    float v1;
};
```

`include/rf/core/sprite_color.hpp`

```cpp
struct SpriteColor
{
    float r;
    float g;
    float b;
    float a;
};
```

`include/rf/core/sprite_batch_key.hpp`

```cpp
struct SpriteBatchKey
{
    std::uint32_t layer;
    std::uint32_t material_index;
    std::uint32_t material_generation;
    std::uint32_t entity_index;
    std::uint32_t entity_generation;
};
```

None of these records has a default member initializer. Value-initialization zeroes every field. Each record is trivially copyable and trivially destructible. `SpriteBatchKey::material_index` is `MaterialHandle::index`. `material_generation` is `MaterialHandle::generation`.

`fill_sprites` and `extract` write `angle` as the `rotation` bits, including `-0` and non-finite values. They then write the pair:

- `angle == 0`, which is also true for `-0`, stores `cos_angle = 1` and `sin_angle = +0`. Sine is not called.
- A non-finite `angle` stores `cos_angle` and `sin_angle` as the quiet NaN `0x7fc00000`. Sine is not called.
- Any other angle stores `deterministic_sincos`. That is a fixed polynomial on doubles (fdlibm coefficients, Cody-Waite reduction) using only `+`, `-`, and `*`. It does not call libm. For `|angle| <= 8192`, the absolute error against the platform `std::sin` and `std::cos` is at most `1e-6`. The bits are the same on MSVC and on gcc/clang.

That pair is what the batching matrix multiplies. `build_commands` does not call sine or cosine for a sprite.

### Light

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

Angles are radians. `direction_*` is not required to be unit length on input. `build_commands` normalizes it with a single-threaded, straight-line normalize and rejects a zero direction (`InvalidArgument`). `tie` is the stable id used when intensities compare equal.

### Camera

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

`include/rf/core/camera_matrices.hpp`

```cpp
struct CameraMatrices
{
    float clip[16];
};

EStatus camera_matrices(const Camera& camera, CameraMatrices& out);
```

World and window are y-up. `aspect` is width divided by height. `half_extent_y` is half the visible world height. The orthographic matrix is column-major, 16 floats. `camera_matrices` returns `EStatus` and does not throw. On failure `out` is unchanged.

Checks, in order:

1. `aspect == 0` is `InvalidArgument`. `-0` compares equal to `0`.
2. `half_extent_y == 0` is `InvalidArgument`.
3. `viewport_width == 0` or `viewport_height == 0` is `InvalidArgument`. `viewport_x` and `viewport_y` may be `0`.

A negative `aspect` or a negative `half_extent_y` is valid. A negative `aspect` flips index 0. A negative `half_extent_y` flips index 5 and also index 0, because `half_x` is the product. The viewport origin, a non-zero viewport extent, and `clear_*` are not matrix terms. The extent is still checked so a camera that covers no pixels is rejected.

On success every element is written. `half_x` is the product `half_extent_y * aspect`. The stored values are the IEEE-754 results of these straight-line expressions, on the calling thread:

| Index | Expression |
| --- | --- |
| 0 | `1 / half_x` |
| 5 | `1 / half_extent_y` |
| 10 | `-1` |
| 12 | `-center_x / half_x` |
| 13 | `-center_y / half_extent_y` |
| 15 | `1` |

Every other index is `+0`. Column 0 is indices 0..3, column 1 is 4..7, column 2 is 8..11, and column 3 is 12..15. Index 10 is the OpenGL clip `m22` for near `-1` and far `1` (`-2 / (far - near) == -1`). Index 14 stays `+0`. There is no y flip: world and window are both y-up. Translation sits at indices 12 and 13, which is what makes the matrix column-major rather than row-major.

For center `(0, 0)`, `half_extent_y == 1`, `aspect == 1`, and any non-zero viewport extent, the bits are `+1` at indices 0, 5, and 15, `-1` at index 10, `-0` at indices 12 and 13, and `+0` everywhere else. The translation terms are `-0` because negating a `+0` center produces `-0`, and dividing that `-0` by a positive `half_x` or `half_extent_y` keeps the sign. A second call with the same `Camera` writes the same 16 bits. The function does not allocate.

`Camera` and `CameraMatrices` are trivially copyable and trivially destructible. Neither aggregate has default member initializers. Value-initialization zeroes every field. `RenderScene::camera` is value-initialized, so a default scene has a zero camera. `fill_materials` and `fill_sprites` do not read or write `camera`.

## Scene and commands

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

The header forward-declares `Light` and the six column records. The caller owns every array. A default scene is empty: a zero camera, null arrays, and zero counts. Core does not allocate the scene. `fill_materials` and `fill_sprites` write into the arrays the caller provided and do not call `operator new` or `malloc`, and do not use a container that grows. They do not read or write `lights`. `build_commands` reads the scene and does not retain the pointers. `MaterialDesc`, `SpriteInstance`, the six column records, `Light`, and `RenderScene` are trivially copyable and trivially destructible.

`Camera camera` is the first member, value-initialized. The six columns, `sprite_count`, and `sprite_capacity` sit before `Light* lights`. Each column has `sprite_capacity` elements, and `sprite_count` is the live prefix. Value-initialization stores null pointers and zero counts.

On failure, both functions leave `sprite_count` or `material_count`, the destination prefix, and `handles` unchanged. The source range and the destination columns must not overlap.

`fill_materials` is material create for one count or many, all or nothing. It checks in this order:

1. `count > 0` and `source == nullptr` is `InvalidArgument`.
2. Any `source[i].normal.generation == 0` is `InvalidArgument`. The caller provides `count` readable elements, including when the count does not fit.
3. `count > material_capacity` is `OutOfCapacity`. Capacity `0` rejects a count of `1`.
4. `count > 0` and `materials == nullptr` is `InvalidArgument`.
5. `count > 0` and `handles == nullptr` is `InvalidArgument`.

On success it copies each desc into `materials[i]`, writes `MaterialHandle{i, 1}` into `handles[i]`, and sets `material_count = count`. Generation `1` is the first live generation. This storage has no per-slot destroy, so a later fill of the same index issues generation `1` again. Count `0` sets `material_count` to `0` and does not read `source` or `handles`. Counts `0`, `1`, and many, and a count equal to capacity, are valid. A count one past capacity leaves the previous fill in place.

`fill_sprites` checks in this order:

1. `count > sprite_capacity` is `OutOfCapacity`. Capacity `0` rejects the first sprite (`count == 1`) before a null `source` is considered.
2. `count > 0` and `source == nullptr` is `InvalidArgument`.
3. `count > 0` and `positions == nullptr` is `InvalidArgument`.
4. `count > 0` and `sizes == nullptr` is `InvalidArgument`.
5. `count > 0` and `rotations == nullptr` is `InvalidArgument`.
6. `count > 0` and `uvs == nullptr` is `InvalidArgument`.
7. `count > 0` and `colors == nullptr` is `InvalidArgument`.
8. `count > 0` and `batch_keys == nullptr` is `InvalidArgument`.

On success it writes index `i` from `source[i]` and sets `sprite_count = count`. Position, size, uv, and color bits are copied, including `-0`. The angle bits are copied. `cos_angle` and `sin_angle` follow the sprite-column rule. Non-finite sprite floats are not rejected here. Count `0` sets `sprite_count` to `0` and does not read or write sprite elements. Counts `1` and many fill the caller arrays. A second fill of the same source into a different set of arrays matches the first. The previous `sprite_count` is not a write offset: the fill starts at index `0`.

Each public command-stream type has its own header. `DrawSpritesCommand::sort_key` is `SortKey` from `include/rf/core/sort_key.hpp`. `draw_sprites_command.hpp` includes that header.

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

There are no default member initializers. Value-initialization zeroes the record. `DrawSpritesCommand` is trivially copyable and trivially destructible.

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

There are no default member initializers. Value-initialization zeroes the record. `BuildStats` is trivially copyable and trivially destructible. `ranges_used` is the debug counter from the determinism contract. It is not hashed.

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

There are no default member initializers. Value-initialization zeroes the record. `GpuSpriteInstance` is trivially copyable and trivially destructible. The record is 14 floats, 56 bytes.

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

There are no default member initializers. Value-initialization zeroes the record, including every index. `LightTile` is trivially copyable and trivially destructible. `indices[i]` for `i < count` is an index into the scene light array. Slots at and after `count` are `0`. The constants are the grid caps: tile edge `128` pixels, `16` point or spot lights stored in one tile, `4` directional lights, and `256` lights in the scene list.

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

The header includes `camera_matrices.hpp` and `build_stats.hpp` and forward-declares `DrawSpritesCommand`, `GpuSpriteInstance`, `MaterialDesc`, `Light`, and `LightTile`. There are no default member initializers. Value-initialization zeroes every field, including a zero `CameraMatrices` and null material, light, and tile pointers. `CommandStream` is trivially copyable and trivially destructible. `command_hash` reads the stream. It does not build one and it does not allocate. `draw_count == 0` does not read `draws`, `instances`, `materials`, `lights`, or the viewport. `instance_count == 0` does not read `instances`. `tile_count == 0` does not read `tiles`. A non-zero count requires that pointer to address that many readable elements.

`viewport_*` is the framebuffer rectangle for a shaded draw, lower left, y-up, in pixels. It is not a matrix term. `materials` and `material_count` are the table a `DrawSprites` material handle indexes. `lights` and `light_count` are the forward-light list for that submit. `tiles` is the caller-owned grid `build_commands` fills. `build_commands` copies the four viewport integers from the camera. It copies `lights` and `light_count` from the scene. It does not write `materials`, `material_count`, the `tiles` pointer, or `tile_capacity`. `viewport_*`, `materials`, `material_count`, `lights`, and `light_count` are not inputs to `command_hash`. `tile_count == 0` appends no tile bytes. A positive `tile_count` appends the tile records below.

`include/rf/core/build_desc.hpp`

```cpp
struct BuildDesc
{
    std::uint32_t thread_count;
};
```

There is no default member initializer. Value-initialization stores `0`. `BuildDesc` is trivially copyable and trivially destructible.

`command_hash` appends the bytes below. `-0` becomes `+0` as the float is appended. Every other float is its IEEE-754 bits. Integers are little-endian. The `u8` type byte is not padded to a wider integer.

1. `u32` `stats.sprite_count`, `u32` `stats.batch_count`, `u32` `stats.clipped_lights`.
2. `u32` command count, which is `2 + draw_count`.
3. `Clear`: `u8` `ECommandType::Clear`, then `clear_r`, `clear_g`, `clear_b`, `clear_a`.
4. `SetCamera`: `u8` `ECommandType::SetCamera`, then `camera.clip[0]` through `camera.clip[15]`.
5. Each `draws[i]` from `0` to `draw_count - 1`: `u8` `ECommandType::DrawSprites`, then `sort_key.value` as `u64`, `pipeline.index`, `pipeline.generation`, `material.index`, `material.generation`, `first_instance`, `instance_count`.
6. `u32` `instance_count`, then each `instances[i]` field in declaration order.
7. When `tile_count > 0`: `u32` `tile_count`, `u32` `tiles_x`, `u32` `tiles_y`, then each `tiles[i]` in order as `u32` `count` and `k_max_lights_per_tile` `u32` indices. Unused index slots are `0`. `tile_count == 0` appends nothing and does not read `tiles`.

The command order is fixed, then sorted:

1. `Clear` from `camera.clear_*`
2. `SetCamera` from `camera_matrices`, with `-0` stored as `+0`
3. `DrawSprites` commands sorted by `SortKey::operator<`

`Clear` and `SetCamera` are not in the draw array. They are the prefix fields above, and they are part of the hash. A build that returns `Ok` always contributes those two commands, including when the sprite count is `0`.

### Sort key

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

One `uint64_t`, high bits first. `pack_sort_key` writes these fields and `unpack_sort_key` reads them back. Each argument is already the field width, so every value fits and pack does not fail. A packed key unpacks to the same five integers. A second pack of the same arguments writes the same bits.

| Bits | Width | Field |
| --- | --- | --- |
| 63..56 | 8 | pass: `Opaque = 0`, `Alpha = 1`, `Premultiplied = 1` |
| 55..48 | 8 | `layer` |
| 47..32 | 16 | pipeline index |
| 31..16 | 16 | material index |
| 15..0 | 16 | sequence |

`operator==` is true when `value` is equal. `operator<` is true when `value` is less. Both are members. Unsigned comparison of `value` is the field order above, because the fields are packed from high bits to low. There is no default member initializer. Value-initialization stores `0`. `SortKey` is trivially copyable and trivially destructible. The functions do not allocate.

`sort_pass` writes the pass byte for a blend mode. `Opaque` writes `0`. `Alpha` and `Premultiplied` both write `1`. Any other enumerator value is `InvalidArgument` and leaves `pass` unchanged.

The low 16 bits are the sequence. Two batches consume two sequences, so those bits differ. The other fields of the two keys stay equal when the batches share a pass, a layer, a pipeline, and a material. The sequence is assigned after the sprite order below. Within one batch it is that batch's first sequence, and each draw consumes a distinct sequence. The field holds every `uint16_t` value, `0` through `65535`. `build_commands` returns `EStatus::OutOfCapacity` when a scene needs a sequence that does not fit in those 16 bits. `pack_sort_key` itself accepts every `uint16_t`.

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

Sprites are ordered by `SpriteKey::operator<` before batching. That comparison is `hi`, then `lo`, which is this field order:

| Word | Field |
| --- | --- |
| hi bits 63..56 | pass |
| hi bits 55..48 | layer |
| hi bits 47..32 | pipeline index |
| hi bits 31..0 | material index |
| lo bits 63..32 | `entity_index` |
| lo bits 31..0 | `entity_generation` |

`pack_sprite_key` writes those bits and `unpack_sprite_key` reads them back. Each argument fits its field. A packed key unpacks to the same six integers. A second pack writes the same bits. `operator==` is true when `hi` and `lo` are both equal. Both operators are members. There are no default member initializers. Value-initialization stores `0`. `SpriteKey` is trivially copyable and trivially destructible. The functions do not allocate.

`sprite_key` packs one sprite. The pass comes from `sort_pass(blend)`. The layer is `sprite.layer`. The pipeline index is the argument. The material index is `sprite.material.index`. The entity fields are `sprite.entity_index` and `sprite.entity_generation`. `material.generation`, the transform, `uv_rect`, and `color` are not key fields. It checks in this order:

1. `blend` is not `Opaque`, `Alpha`, or `Premultiplied`: `InvalidArgument`.
2. `sprite.layer > 255`: `InvalidArgument`.
3. `pipeline_index > 65535`: `InvalidArgument`.

On failure `out` is unchanged. On success `out` is the packed key. Two sprites that share a pass, a layer, a pipeline, and a material index still order by entity index, then generation. A smaller entity index is less even when its generation is larger. `Alpha` and `Premultiplied` share pass `1`, so they compare equal when the other fields are equal. `Opaque` (pass `0`) is less than `Alpha` when the other fields are equal.

The draw sequence is a pure function of this order. Equal keys are not expected. The sort is stable on `(hi, lo)`.

Draws sort by `SortKey::operator<` only: pass, then layer, then pipeline, then material, then sequence. They do not sort by depth. Opaque and transparent draws use that same key. Within one batch, painter's order is entity index, then entity generation. A depth sort of transparent sprites is not in v1.

### Batching

After the sprite sort, a batch is a maximal run with the same pass, layer, pipeline, and material. One `DrawSprites` command per run. One instanced draw of a unit quad per command.

The instance payload is `GpuSpriteInstance` in batch order. `cos(rotation)` and `sin(rotation)` below are the stored `cos_angle` and `sin_angle`. `build_commands` does not call the math library for a sprite. The 2x3 world matrix is:

```
xx = scale_x * width * cos(rotation)
xy = -scale_y * height * sin(rotation)
tx = x
yx = scale_x * width * sin(rotation)
yy = scale_y * height * cos(rotation)
ty = y
```

A rotation that compares equal to zero, including `-0`, uses `cos = 1` and `sin = 0` and does not call the math library. The products match that formula, including a non-finite product.

`build_commands` multiplies the stored pair. It does not call sine or cosine. The pair comes from `deterministic_sincos`, so the same scene has one `command_hash` on MSVC and on gcc/clang. `Alpha` and `Premultiplied` share a pass and do not share a pipeline index, so they do not batch together.

GPU upload stays inside GL 4.1 core, because persistent mapped buffers (`glBufferStorage`, `GL_MAP_PERSISTENT_BIT`) are OpenGL 4.4 and are not part of the macOS 4.1 profile. `submit` keeps three instance buffers, each a 56-byte record store. Each submit takes the next one. A buffer is created with `glBufferData` the first time it is used, sized to that write, and replaced only when a later write is larger. There is no per-frame orphan and no `glBufferSubData`. The write is `glMapBufferRange` at offset 0 for `instance_count * 56` bytes with `GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_UNSYNCHRONIZED_BIT`, a copy of every instance in `[0, instance_count)`, and `glUnmapBuffer`. A non-finite field in that prefix unmaps, does not draw, does not fence, does not advance the ring, and returns `InvalidArgument`. The clear may already be stored. The buffer's previous `glFenceSync` is waited with `glClientWaitSync` first, and only that fence. A buffer that has not been used yet is not waited. After the draws, that buffer is fenced. `instance_count == 0` does not touch the ring. The CPU frame ring still refuses a slot while its epoch fence is open. A count above the device capacity is `OutOfCapacity` and does not upload. Instanced drawing is `glDrawArraysInstanced` (core since 3.1). The shaded sprite uses it on a four-vertex strip, one draw per command whose `instance_count` is greater than 0. No bindless textures, no SSBOs, no compute.

### Frame lifetime

Each public type has its own header. `k_frames_in_flight_default` lives with the desc it defaults.

`include/rf/core/frame_ring_desc.hpp`

```cpp
struct FrameRingDesc
{
    std::uint32_t frames_in_flight;
    std::uint32_t instance_capacity;
};

constexpr std::uint32_t k_frames_in_flight_default = 2;
```

There are no default member initializers. Value-initialization zeroes both fields. `FrameRingDesc` is trivially copyable and trivially destructible. `k_frames_in_flight_default` is `2`. `init` does not substitute it: a caller who wants that count passes it.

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

The header includes `buffer_handle.hpp`. There are no default member initializers. Value-initialization zeroes the record, including an empty `instance_buffer`. `FrameSlot` is trivially copyable and trivially destructible.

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

The header includes `frame_slot.hpp` and `EStatus.hpp` and forward-declares `FrameRingDesc`, `BufferHandle`, `TextureHandle`, and `PipelineHandle`. `FrameRing` owns the deletion queue. It is not copyable and not trivially copyable. The destructor frees that queue and does not throw. A default-constructed ring is not initialized.

This is the CPU-side slot table. It does not create GPU objects and it does not call OpenGL. `instance_buffer` stays `{0, 0}`. `frames_in_flight` is `k_frames_in_flight_default` unless the caller passes another value in `1..4`. Epoch `n` uses slot `n % frames_in_flight`. A GPU resource destroyed while a submitted epoch still references it stays alive until that epoch's fence signals. The deletion queue is ordered by epoch, not by pointer or handle index. `TextureHandle`, `BufferHandle`, and `PipelineHandle` are the GPU resources. `MaterialHandle` is CPU data and is not a queue entry.

`init` checks, in order:

1. `frames_in_flight == 0` or `frames_in_flight > 4` is `InvalidArgument`.
2. `frames_in_flight > 1` and `instance_capacity > uint32_max / (frames_in_flight - 1)` is `InvalidArgument`. The product is the last slot's instance offset.
3. The ring is already initialized is `InvalidArgument`.

On failure the ring is unchanged. On success each slot `i` in `0 .. frames_in_flight - 1` stores `epoch == 0`, an empty buffer, `instance_offset == i * instance_capacity`, and `instance_capacity` from the desc. Offsets and capacities are instance counts, not bytes. No epoch is selected. The queue is empty. `instance_capacity == 0` is valid.

`select` checks, in order:

1. The ring is not initialized is `InvalidArgument`.
2. No epoch has been selected and `epoch != 0` is `InvalidArgument`. The first epoch is `0`.
3. An epoch has been selected and `epoch > latest + 1` is `InvalidArgument`. Epochs do not skip.
4. An epoch has been selected and `epoch < latest` is `InvalidArgument`. An older epoch is not reselected.
5. `epoch == latest` writes `slot_index = epoch % frames_in_flight` and returns `Ok`. The slot is unchanged.
6. Otherwise the index is `epoch % frames_in_flight`. That slot is still held by an open fence is `OutOfCapacity`.

On failure `slot_index` is unchanged and no slot is written. On success of a new epoch the slot's `epoch` becomes that epoch, its fence is open, and `instance_offset`, `instance_capacity`, and `instance_buffer` stay as `init` wrote them.

`slot` checks, in order: the ring is not initialized is `InvalidArgument`; `index >= frames_in_flight` is `InvalidArgument`. On failure `out` is unchanged. On success `out` is a copy of that slot. Before the first `select` of a slot, `epoch` is still `0`.

`complete_fence` checks, in order:

1. The ring is not initialized is `InvalidArgument`.
2. No epoch has been selected, or `epoch` is greater than the latest selected epoch, is `InvalidArgument`.
3. The slot `epoch % frames_in_flight` still stores that epoch and its fence is open: the fence closes and every queue entry with that epoch is retired. Returns `Ok`.
4. That slot already moved to a later epoch, or its fence is already closed, returns `Ok`. The fence is a latch.

On failure the queue and the fences are unchanged. Retirement removes only the signaled epoch. A later epoch's entries stay, in their previous relative order.

`destroy` checks, in order:

1. The ring is not initialized is `InvalidArgument`.
2. `handle.generation == 0` is `InvalidArgument`.
3. That epoch is not a selected epoch whose fence is still open is `InvalidArgument`.
4. The same kind, index, generation, and epoch is already queued returns `Ok` and does not grow the queue.
5. The queue cannot grow returns `OutOfMemory` and leaves the queue unchanged.

On success the entry is inserted so the queue stays ordered by ascending epoch. Equal epochs keep insertion order. Handle index is not a key. A second `destroy` of the same resource for a different still-open epoch appends another entry. `resolve` stays `Ok` until every such entry is retired.

`resolve` checks, in order: the ring is not initialized is `InvalidArgument`; `handle.generation == 0` is `StaleHandle`; an entry with that kind, index, and generation is still queued returns `Ok`; otherwise `StaleHandle`. A retired resource is `StaleHandle`.

`build_commands` itself does not talk to the GPU. It writes a `CommandStream` whose instance storage the caller reserved. Growth past `instance_capacity` or `draw_capacity` returns `EStatus::OutOfCapacity`. The steady-state check is that a second build into the same reserved storage does not grow those counts' capacities.

## Backend interface

Core defines the seam. The OpenGL target implements it. There is one device class, not a plugin registry. One public type per header.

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

`Rgba8Unorm` is 1, `Rgba8Srgb` is 2, and `Rgba8Normal` is 3. Zero is not a named format. `Rgba8Srgb` is albedo. `Rgba8Normal` is a linear tangent-space normal, stored as `GL_RGBA8`. Sampling an sRGB albedo converts to linear in the shader. Lighting is linear. The default framebuffer is sRGB when the platform surface can be, and the shader writes linear color for the hardware conversion. If the surface cannot be sRGB, the shader applies the encode. Those conversions belong to the shaded draw, not to texture creation.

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

The header includes `ETextureFormat.hpp`. There are no default member initializers. Value-initialization is a zero size and format `0`. The record is trivially copyable and trivially destructible. A zero width or a zero height is not a valid texture.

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

There are no default member initializers. Value-initialization is a null pointer and zeroes. The record is trivially copyable and trivially destructible. Each texel is `RGBA8`, so a tight row is `width * 4` bytes. `stride_bytes` is that row or larger, and it is a multiple of 4.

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

`Vertex` is 1, `Index` is 2, and `Uniform` is 3. Zero is not a named use.

### Buffer description

`include/rf/core/buffer_desc.hpp`

```cpp
struct BufferDesc
{
    std::uint32_t size_bytes;
    EBufferUse use;
};
```

The header includes `EBufferUse.hpp`. There are no default member initializers. Value-initialization is size `0` and use `0`. The record is trivially copyable and trivially destructible. Size `0` is not a valid buffer.

### Pipeline description

`include/rf/core/pipeline_desc.hpp`

```cpp
struct PipelineDesc
{
    EBlendMode blend;
};
```

The header includes `EBlendMode.hpp`. There is no default member initializer. Value-initialization is blend `0`, which is not a named blend. The record is trivially copyable and trivially destructible. Core passes only `EBlendMode`. Shader source is not a Core field.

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

The header includes `EStatus.hpp` and the three GPU handle headers. It forward-declares `TextureDesc`, `TextureUpload`, `BufferDesc`, `PipelineDesc`, and `CommandStream`. Copy is deleted. The destructor is defined in a Core `.cpp`, so the vtable has a home and Core is not header-only. No `dynamic_cast`. No RTTI. Tests of Core do not subclass `Device`. They hash the stream. Backend tests use `GlDevice`.

`submit` consumes a stream in order: clear, then camera uniforms and one instanced draw per `DrawSprites` command. It does not throw. `GlDevice::submit` writes the clear into the framebuffer the caller has bound, then draws. The checks are in the `GlDevice` section. The shaded draw is specified under Lighting.

Builtin pipelines are the three blend modes. Shader source lives in the backend.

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

There are no default member initializers. Value-initialization zeroes every field. The record is trivially copyable and trivially destructible. `frames_in_flight` and `instance_capacity` initialize the owned frame ring. The other three fields are the handle-table capacities. Capacity `0` is valid and issues no handle of that kind.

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

The header includes `device.hpp`, `frame_ring.hpp`, and `EBlendMode.hpp`, and forward-declares `GlDeviceDesc`. Namespace `rf::gl`. `GlDevice` owns a `FrameRing` and the GL names for textures, buffers, and pipelines. It is not copyable. The destructor deletes every GL name still held, including names waiting on the deletion queue, frees the tables, and does not throw. If it holds no GL name, it does not call GL. A default-constructed device is not initialized. It does not create a context and it does not call `load_functions`. The caller makes a 4.1 core context current and loads the committed loader before a call that touches GL.

Handles follow the Core rule. Generation `0` is never issued. The first live generation is `1`. Destroy bumps the generation and skips `0` on wrap. The next create reuses the most recently destroyed index. Index `0` is a valid slot.

`init` checks, in order. On failure the device is unchanged.

1. `frames_in_flight` outside `1..4` is `InvalidArgument`.
2. `frames_in_flight > 1` and `instance_capacity > uint32_max / (frames_in_flight - 1)` is `InvalidArgument`.
3. Already initialized is `InvalidArgument`.
4. A table allocation fails is `OutOfMemory`. Capacity `0` allocates nothing.
5. The owned frame ring is then initialized with `frames_in_flight` and `instance_capacity`. A failure frees the tables and leaves the device uninitialized.

On success every free list is empty and the next index is `0`. No epoch is open.

`begin_frame` checks, in order. Not initialized is `InvalidArgument`. Otherwise the owned ring selects that epoch. A newly opened fence is recorded. Reselecting an epoch that is already open returns `Ok` and does not record a second fence. Reselecting the newest epoch after `end_frame` closed it returns `Ok` and does not open a fence. On failure the open-epoch list is unchanged.

`end_frame` checks, in order. Not initialized is `InvalidArgument`. Otherwise the owned ring completes that fence. On failure no GL name is deleted. On success that epoch is no longer open, and every queued GL name whose ring `resolve` is now `StaleHandle` is deleted. A second `end_frame` on a fence that is already closed is `Ok`.

`create_texture` checks, in order. On failure `out` is unchanged and no handle is issued. A GL name created for a failed attempt is deleted before return.

1. Not initialized is `InvalidArgument`.
2. `width == 0` or `height == 0` is `InvalidArgument`.
3. `format` other than `Rgba8Unorm`, `Rgba8Srgb`, or `Rgba8Normal` is `InvalidArgument`.
4. The texture table is full is `OutOfCapacity`.
5. A loader pointer this call needs is null is `BackendFailure`.
6. `width` or `height` greater than `GL_MAX_TEXTURE_SIZE` is `InvalidArgument`. A query failure is `BackendFailure`.
7. `glGenTextures` or `glTexImage2D` fails is `BackendFailure`.

On success the texture is `GL_TEXTURE_2D` storage with no pixels. `Rgba8Unorm` and `Rgba8Normal` use `GL_RGBA8`. `Rgba8Srgb` uses `GL_SRGB8_ALPHA8`. The texel format is `GL_RGBA` / `GL_UNSIGNED_BYTE`. Min and mag filters are `GL_NEAREST`. Wrap S and T are `GL_CLAMP_TO_EDGE`. The previous `GL_TEXTURE_BINDING_2D` is restored. `out` is the live pair. The GL name is non-zero.

`upload_texture` checks, in order. On failure the handle stays live. A check that does not call GL leaves texels unchanged.

1. Not initialized is `InvalidArgument`.
2. The handle is stale is `StaleHandle`. Generation `0`, an index outside the table, a free slot, and a mismatched generation are stale.
3. `pixels == nullptr` is `InvalidArgument`.
4. `width` or `height` differs from the texture is `InvalidArgument`.
5. `stride_bytes` is smaller than `width * 4`, is not a multiple of 4, or the row length does not fit in `GLint`, is `InvalidArgument`. A byte-size product that does not fit in `uint32_t` is `InvalidArgument`.
6. A loader pointer this call needs is null is `BackendFailure`.
7. `glTexSubImage2D` fails is `BackendFailure`.

On success every texel is replaced. `GL_UNPACK_ALIGNMENT` is set to 1 for the call and restored. `GL_UNPACK_ROW_LENGTH` is `stride_bytes / 4` and is restored. The previous texture binding is restored.

`create_buffer` checks, in order. On failure `out` is unchanged.

1. Not initialized is `InvalidArgument`.
2. `size_bytes == 0` is `InvalidArgument`.
3. `use` other than `Vertex`, `Index`, or `Uniform` is `InvalidArgument`.
4. The buffer table is full is `OutOfCapacity`.
5. A loader pointer this call needs is null is `BackendFailure`.
6. `glGenBuffers` or `glBufferData` fails is `BackendFailure`. The name is deleted.

On success the target is `GL_ARRAY_BUFFER`, `GL_ELEMENT_ARRAY_BUFFER`, or `GL_UNIFORM_BUFFER`. Usage is `GL_DYNAMIC_DRAW`. Storage is allocated with a null data pointer. The previous binding for that target is restored. `out` is the live pair.

`write_buffer` checks, in order. On failure the handle stays live. A check that does not call GL leaves bytes unchanged.

1. Not initialized is `InvalidArgument`.
2. The handle is stale is `StaleHandle`.
3. `offset` greater than `size_bytes`, or `size` greater than `size_bytes - offset`, is `InvalidArgument`.
4. `size > 0` and `data == nullptr` is `InvalidArgument`.
5. `size == 0` is `Ok`. `data` is not read. GL is not called.
6. A loader pointer this call needs is null is `BackendFailure`.
7. `glBufferSubData` fails is `BackendFailure`.

On success those bytes are replaced. The previous binding is restored.

`create_pipeline(desc, out)` compiles the backend builtin vertex and fragment source. `create_pipeline(desc, vertex_source, fragment_source, out)` compiles those strings. The builtin strings are non-null. Both check, in order. On failure `out` is unchanged and no handle is issued. Every shader name and every program name created for that attempt is deleted before return.

1. Not initialized is `InvalidArgument`.
2. `blend` other than `Opaque`, `Alpha`, or `Premultiplied` is `InvalidArgument`. No shader is created.
3. `vertex_source == nullptr` or `fragment_source == nullptr` is `InvalidArgument`. No shader is created.
4. The pipeline table is full is `OutOfCapacity`. No shader is created.
5. A loader pointer this call needs is null is `BackendFailure`.
6. A shader name of 0, a compile failure, a program name of 0, or a link failure is `BackendFailure`.

On success the GL name is a program object. It is not a separate program-pipeline object. The shaders are detached and deleted. The program stays. The blend is stored. `glBlendFunc` is not called at create. The builtin source is the 4.1 core forward shader under Lighting. It links. All three blends use that source and store their own blend. `glBlendFunc` runs at draw time from the stored blend.

`destroy_texture`, `destroy_buffer`, and `destroy_pipeline` check, in order.

1. Not initialized is `InvalidArgument`.
2. The handle is stale is `StaleHandle`. A second destroy of the same pair is `StaleHandle`.
3. An open frame fence exists. The pair is queued on the owned ring for the newest open epoch. The GL name stays allocated. The handle slot is then retired, so a later device call with that pair is `StaleHandle`, while `frame_ring().resolve` on that pair stays `Ok` until that fence completes. The queue cannot grow is `OutOfMemory`, and the handle stays live.
4. No frame fence is open. The GL name is deleted, then the slot is retired. A delete error is `BackendFailure` and the handle stays live.

`end_frame` deletes a queued name only once `frame_ring().resolve` for that pair is `StaleHandle`. Completing an older epoch does not delete a name queued on a newer open epoch. The destructor deletes live names and queued names even if a fence is still open.

`texture_name`, `buffer_name`, `pipeline_name`, and `pipeline_blend` check, in order. Not initialized is `InvalidArgument`. A stale handle is `StaleHandle` and `out` is unchanged. On success `out` is the GL name or the stored blend. A name query after `destroy_*` is `StaleHandle` even while the queued GL name still exists.

`frame_ring` returns the owned ring. Before `init` that ring is not initialized.

`submit` checks, in order. It does not throw. It does not modify the stream, so `command_hash` is unchanged. It does not call `begin_frame` or `end_frame`.

1. Not initialized is `InvalidArgument`. The stream is not read. GL is not called.
2. A non-finite clear channel, in the order `clear_r`, `clear_g`, `clear_b`, `clear_a`, is `InvalidArgument`. GL is not called.
3. `draw_count > 0` runs the shaded-draw checks under Lighting. A failure returns before GL. `draw_count == 0` does not read draws, instances, materials, lights, or the viewport.
4. A loader pointer this call needs is null is `BackendFailure`. GL is not called.
5. Draw objects are created when `draw_count > 0`. A failure leaves the framebuffer unchanged.
6. The clear runs. A GL call fails is `BackendFailure`.
7. When `draw_count > 0`, each draw runs. A GL failure is `BackendFailure`.

A check that returns before any GL call leaves the bound framebuffer unchanged.

The clear target is the draw framebuffer the caller bound before `submit`. That is the offscreen drawable (the GLX pbuffer, or a hidden window on Windows) or a framebuffer object. `submit` does not allocate it and does not read `stats` or the capacities. `draw_count == 0` does not read the camera matrix, `draws`, or `instances`. A shaded draw reads the camera matrix and the viewport.

For the clear, scissor, dither, and `GL_FRAMEBUFFER_SRGB` are disabled and the color mask is set to all true. Those four are then restored. Dither and an sRGB encode would change the stored bytes. With them off, an 8-bit channel is the unsigned normalized value of the clear float: clamp to `[0, 1]`, then `round(c * 255)` with ties to even. `-0` and `+0` store `0`. A channel below `0` or above `1` clamps. Draw and read buffers are set to the same color buffer and left there, so `glReadPixels` sees the clear: `GL_COLOR_ATTACHMENT0` when a framebuffer object is bound, otherwise `GL_BACK` when `GL_DOUBLEBUFFER` is true and `GL_FRONT` when it is not. `glClearColor` takes the four floats. `glClear` uses `GL_COLOR_BUFFER_BIT` only.

A call that invokes GL drains `glGetError` before that work and again before it returns. `Ok` leaves the flag clear. `BackendFailure` from that work also leaves the flag clear. The status is the error. A check that returns before any GL call does not drain the flag.

`glGetError` after each `Ok` is `GL_NO_ERROR`.

## Platform

One public type per header, under `include/rf/platform/`. Those headers do not include Win32, X11, or OpenGL headers. Win32 and X11 are the two window implementations. Cocoa is not implemented. The namespace is `rf::platform`.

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

`include/rf/platform/EKey.hpp`

```cpp
enum class EKey : std::uint16_t
{
    Unknown = 0,
    A = 1,
    // B through Z, then Digit0 through Digit9,
    // then Left, Right, Up, Down, Escape, Shift, Control, Alt.
};
```

The set is the letters `A` through `Z`, the digits `Digit0` through `Digit9`, the arrows `Left`, `Right`, `Up`, `Down`, `Escape`, and the mouse-modifier keys `Shift`, `Control`, and `Alt`. `Unknown` is 0. `A` is 1. The rest follow in that order: `Z` is 26, `Digit0` is 27, `Digit9` is 36, `Left` is 37, `Right` is 38, `Up` is 39, `Down` is 40, `Escape` is 41, `Shift` is 42, `Control` is 43, `Alt` is 44. A left or right modifier is that same enumerator.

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

No default member initializers. Value-initialization zeroes every field. The record is trivially copyable and trivially destructible.

`major` and `minor` for a context request are 4 and 1. `core_profile` is true. A context that reports a higher 4.x core version is accepted. The loader exposes only 4.1 entry points, so the extra version cannot be used by accident.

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
    Native* native_;
};
```

The header includes `EStatus.hpp` and forward-declares `WindowDesc` and `Event`. `Native` is a private incomplete type. The `.cpp` for the platform being built defines it. Private methods on `Window` open, close, pump, and drain that native window. They are not a second public type. Copy is deleted. Move transfers the native window. A moved-from window is empty, the same as a default window. The destructor closes an open window and does not throw.

`create` checks, in order. The first failure returns and leaves the window unchanged.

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
3. Otherwise the platform queue is pumped into an internal queue. `poll` writes `min(capacity, queued)` events, sets `count` to that number, and removes those events. Events past `capacity` stay queued. `capacity == 0` writes nothing, sets `count` to 0, and leaves the queued events in place, including events just pumped. The return is `Ok`.

Growing that queue fails as `OutOfMemory`. `count` is unchanged, and events already queued stay queued. There is no callback and no listener registry. Order is the queue order. It is not part of `command_hash`.

`KeyDown` and `KeyUp` carry `EKey`. A key outside the set is `Unknown`. A key press that produces a Unicode scalar also appends `Text`, with `text_codepoint` set and the other fields zero. `MouseDown` and `MouseUp` use `Left`, `Middle`, and `Right`. Button 1 is `Left`, button 2 is `Middle`, button 3 is `Right`. The wheel is not an event. `Close` is queued when the user asks the window to close. The window stays open until `destroy`.

`swap` on a window that is not open is `InvalidArgument`. `swap` on an open window is `Unsupported`. There is no GL drawable to present.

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
    Native* native_;

    EStatus open_native(const GlContextDesc& desc);
    void close_native();
    EStatus bind_native();
};
```

The header includes `EStatus.hpp` and forward-declares `Window` and `GlContextDesc`. Copy is deleted. Move transfers the context. A moved-from context is empty. The destructor calls `destroy` and does not throw. Private methods open, bind, and close the native context. They are not a second public type.

`create` checks, in order. The first failure returns and leaves the context closed, except check 1, which leaves the open context as it was.

1. This context is already open is `InvalidArgument`.
2. `major != 4` or `minor < 1` is `Unsupported`. A request of 4.1, or of 4 with a higher minor, passes. The display is not opened.
3. `core_profile == false` is `Unsupported`. `debug` is not a check. The display is not opened.
4. `offscreen == false` and `window == nullptr` is `InvalidArgument`. The pointer is not dereferenced.
5. `offscreen == true` and (`offscreen_width == 0`, `offscreen_height == 0`, or either extent `> 65535`) is `InvalidArgument`. The window pointer is not read.
6. `offscreen == false` is `Unsupported`. v1 does not create a context on a window drawable, and it does not adopt a foreign `HWND` or X window. The pointer is not dereferenced. `Window::swap` stays `Unsupported`.
7. Otherwise an offscreen context is opened. The window pointer is not read.

`offscreen == true` ignores the window pointer. Linux opens its own X display and creates a GLX pbuffer (`GLX_PBUFFER_BIT`, no mapped window, no EGL) with `glXCreateContextAttribsARB` at the requested core version. `XOpenDisplay` is retried when the server resets after its last client disconnects. Windows creates a hidden window (no `WS_VISIBLE`) and a WGL context with `wglCreateContextAttribsARB`. That hidden window is the reliable WGL path. `debug == true` requests a debug context. `debug == false` does not.

The display or device cannot be opened, GLX or WGL cannot create the context, the driver's pbuffer or window limit rejects the size, the context is not a core profile, or the reported version is below the request: `BackendFailure`. Nothing is left open. An allocation failure is `OutOfMemory`. A reported core version higher than the request, and at least 4.1, is success. Mesa may report `4.5 (Core Profile)` for a 4.1 request.

A successful `create` does not leave the new context current. It may clear the calling thread's current context while it reads the version.

`make_current` on a context that is not open is `Unsupported`. On an open context it binds the pbuffer, or the hidden window, and returns `Ok`. A second `make_current` is `Ok`. The bind fails as `BackendFailure` and leaves the context open. `destroy` on a context that is not open is `Ok`. `destroy` of an open context unbinds it when it is current, releases the native objects, and returns `Ok`. A second `destroy` is `Ok`. Another context's current binding is left alone.

## Threading

```cpp
EStatus build_commands(const RenderScene& scene, const BuildDesc& desc, CommandStream& out);
```

`include/rf/core/build_commands.hpp`

The header includes `EStatus.hpp` and forward-declares `RenderScene`, `BuildDesc`, and `CommandStream`. The function does not throw. On failure `out` is unchanged.

`thread_count == 1` does not spawn a thread and writes each instance on the caller, in batch order. `thread_count == 0` is `InvalidArgument` and does not read the scene. `thread_count > 1` reads the scene and splits the sprites. `ranges_used` is `0` when `sprite_count == 0`, and `min(thread_count, sprite_count)` otherwise.

Checks, in this order. The first failure returns and leaves `out` unchanged.

1. `thread_count == 0` is `InvalidArgument`.
2. `sprite_count > sprite_capacity` is `InvalidArgument`.
3. `sprite_count > 0` and a null column is `InvalidArgument`. The columns are checked in order: `positions`, `sizes`, `rotations`, `uvs`, `colors`, `batch_keys`.
4. `material_count > material_capacity` is `InvalidArgument`.
5. `material_count > 0` and `materials == nullptr` is `InvalidArgument`.
6. For each sprite, in index order:
   1. A non-finite float, in the order `positions.x`, `positions.y`, `rotations.angle`, `sizes.scale_x`, `sizes.scale_y`, `sizes.width`, `sizes.height`, `uvs.u0`, `uvs.v0`, `uvs.u1`, `uvs.v1`, `colors.r`, `colors.g`, `colors.b`, `colors.a`, is `InvalidArgument`. The derived sine and cosine are not a separate check.
   2. `batch_keys.material_index >= material_count` or `batch_keys.material_generation != 1` is `StaleHandle`. Generation `1` is the only generation `fill_materials` issues.
   3. The blend is the addressed material's `blend`. The pipeline index is `0` for `Opaque`, `1` for `Alpha`, and `2` for `Premultiplied`. `sprite_key` then packs that pass, the layer, that pipeline index, and the material index. A bad blend or a `layer > 255` is `InvalidArgument`.
   4. `batch_keys.material_index > 65535` is `OutOfCapacity`. The draw key's material field is 16 bits. `65535` fits.
7. A non-finite camera float, in the order `center_x`, `center_y`, `half_extent_y`, `aspect`, `clear_r`, `clear_g`, `clear_b`, `clear_a`, is `InvalidArgument`.
8. `camera_matrices` is applied to a temporary. A failure returns that function's status.
9. A non-finite temporary `clip` element, index `0` through `15`, is `InvalidArgument`.
10. `sprite_count > instance_capacity` is `OutOfCapacity`.
11. `sprite_count > 0` and `instances == nullptr` is `InvalidArgument`.
12. Sort storage cannot be allocated is `OutOfMemory`. The attempt may happen before check 6. A sprite or camera failure still returns that earlier status. `OutOfMemory` is returned only when those checks passed.
13. When `sprite_count > 0`, the instance scratch cannot be allocated is `OutOfMemory`. This includes `thread_count == 1`.
14. The batch count is greater than `65536` is `OutOfCapacity`. One draw uses one sequence. Sequences `0` through `65535` fit. `65536` draws fit. `65537` does not.
15. The batch count is greater than `draw_capacity` is `OutOfCapacity`. Zero draws and `draw_capacity == 0` is success.
16. The batch count is greater than `0` and `draws == nullptr` is `InvalidArgument`.
17. Each instance is checked before `out` is written. A non-finite field is `InvalidArgument`. A product of a finite scale, size, and stored sine or cosine can still overflow. On a direct write, the check is those products. The stable-sort path evaluates the instance into scratch and reads it there. `out` is not written on that failure. `build_commands` multiplies the stored pair. It does not call sine or cosine.
18. `light_count > light_capacity` is `InvalidArgument`.
19. `light_count > k_max_lights` is `OutOfCapacity`. `256` fits. `257` does not. The light array is not read.
20. `light_count > 0` and `lights == nullptr` is `InvalidArgument`.
21. Each light, in index order. The first failure returns. A type other than the four named values is `InvalidArgument`. A non-finite field after the type, in struct order, is `InvalidArgument`. A non-finite `color * intensity` channel is `InvalidArgument`. A directional or spot light whose `direction_x * direction_x + direction_y * direction_y` is `0` is `InvalidArgument`. A point or spot light whose `range` is not greater than `0` is `InvalidArgument`. A spot light whose `inner_angle < 0` or whose `outer_angle < inner_angle` is `InvalidArgument`. The second ambient light is `InvalidArgument`. The fifth directional light is `OutOfCapacity`. Point and spot lights are not rejected for count. They are culled per tile below.
22. When the list has at least one point or spot light, the grid is `tiles_x = ceil(viewport_width / 128)` and `tiles_y = ceil(viewport_height / 128)`, using integer division that does not overflow. `viewport_width` and `viewport_height` are already non-zero. A product `tiles_x * tiles_y` that does not fit in `uint32_t`, or that is greater than `tile_capacity`, is `OutOfCapacity`. A positive product and `tiles == nullptr` is `InvalidArgument`. No point or spot light skips this check and does not read `tiles`.

Sprite keys are packed during check 6 when sort storage exists. The layer, material index, and entity tie-break come from `batch_keys`. Sprites are ordered by `SpriteKey::operator<`. Equal keys keep their input order. When `sprite_count > 1`, every key shares the same pass, layer, and pipeline (the top 32 bits of `hi`), `lo` is already non-decreasing, and every material index is below 256, the order is a stable counting sort on that material index. If every `angle` also compares equal to zero, that order is written straight into `out.instances` after the checks above. Otherwise, when every material index is below 256, every pipeline index is below 4, `lo` is non-decreasing, and there are at most 64 distinct `(pass, layer, pipeline)` groups, the order is a stable count on those groups in key order, then material. Empty bins are skipped. An angle that compares equal to zero writes `out.instances` directly with the stored `1` and `+0`. Any other angle multiplies the stored pair and writes `out.instances` directly. Every remaining scene uses `std::stable_sort`, evaluates into scratch, and copies. The counting-sort temporary, the key block, the group counts, and the scratch are kept on the calling thread and reused up to the largest size that thread has built. They are freed when that thread exits. `std::stable_sort` may allocate a temporary of its own and frees it before return. The function does not allocate the draw or instance arrays and does not retain scene or stream pointers.

A batch is a maximal run of equal sprite-key `hi` words after that sort. One `DrawSprites` per run. `pipeline` is `PipelineHandle{pipeline_index, 1}`. `material` is the first sprite's material handle. `first_instance` is the running instance cursor, and the first draw starts at `0`. `instance_count` is the run length. The draw's `SortKey` uses the run's pass, layer, pipeline index, material index, and the sequence, which is that draw's index. Draws are written already ordered by `SortKey::operator<`. Instances use the batching matrix above and are written in that same order. Each stored float, including `uv_rect`, `color`, the clear color, and the clip matrix, stores `-0` as `+0`. `stats.sprite_count` is the scene sprite count. `stats.batch_count` is the draw count. `draw_count` and `instance_count` are replaced, not incremented. The capacities are not modified. `viewport_x`, `viewport_y`, `viewport_width`, and `viewport_height` are copied from the camera. `materials` and `material_count` are left unchanged. `lights` and `light_count` are copied from the scene. `tiles` and `tile_capacity` are left unchanged. A second build into the same storage with the same scene writes the same bytes and the same hash.

No point or spot light writes `tile_count = 0`, `tiles_x = 0`, `tiles_y = 0`, and `stats.clipped_lights = 0`, and does not read or write tile elements. Otherwise the grid is written on the calling thread after the workers have joined. Tile `(tx, ty)` is stored at `ty * tiles_x + tx`. `ty = 0` is the bottom row, y-up, matching `gl_FragCoord`. Each stored `LightTile` has `count <= 16`. `indices[0 .. count)` are the kept light indices in ascending input order. The remaining index slots are `0`.

The tile's closed world rectangle is the image of its closed pixel edges. Pixel edges are `x0 = viewport_x + tx * 128`, `x1 = viewport_x + min((tx + 1) * 128, viewport_width)`, and the same in `y`. A window coordinate maps by `clip = ((window - viewport_origin) / viewport_extent) * 2 - 1` and `world = center + clip * half`, with `half_x = half_extent_y * aspect` and `half_y = half_extent_y`. The rectangle uses the min and max of each pair of edges, so a negative `aspect` or `half_extent_y` still produces a closed box. The expressions are straight-line float arithmetic on the calling thread.

A point light overlaps that box when the squared distance from `(position_x, position_y)` to the box is `<= range * range`. Distance is `0` inside the box. Equality overlaps, so a light on a shared edge is in both tiles. A spot light overlaps when that disk test passes and its closed infinite outer cone overlaps the box. `outer_angle >= π` skips the cone test and uses the disk. The cone's axis is the travel direction normalized with `1 / sqrt`. A point `p` is inside the cone when `dot(p - position, axis) >= length(p - position) * cos(outer_angle)`, apex included. `cos` and `sin` are `deterministic_sincos(outer_angle)` on the calling thread. The apex inside the box overlaps. A corner inside the cone overlaps. A boundary ray that touches the box overlaps. That cosine is the threshold. The ray directions are the axis rotated by `+outer_angle` and `-outer_angle`.

Point and spot lights are tested in ascending `tie`, then ascending input index. That order does not change the set. A tile keeps the 16 highest intensities. Equal intensity keeps the lower `tie`. Equal intensity and equal `tie` keep the lower input index. The kept indices are then stored in ascending input index so a later sum walks them in the same order as the full list. A point or spot light that overlaps at least one tile and is absent from at least one of those tiles increments `clipped_lights` by one. It is not incremented once per tile. A light that overlaps no tile is off-screen and is not clipped. Ambient and directional lights are not tile entries. Directional lights stay in the global list. More than four of them already failed check 21. More than one ambient already failed the same check.

The grid is built on the calling thread in v1, after the joins and before `command_hash`. `thread_count` does not change tile bytes or the hash.

The empty scene for the hash oracle has `sprite_count == 0`, `material_count == 0`, null arrays, zero capacities, and a camera `camera_matrices` accepts: center `(0, 0)`, `half_extent_y == 1`, `aspect == 1`, viewport origin `(0, 0)`, extent `(1, 1)`, clear `(0, 0, 0, 0)`. A default scene fails check 8 because `aspect == 0`. The empty scene returns `Ok`, `draw_count == 0`, `instance_count == 0`, `batch_count == 0`, `clipped_lights == 0`, and `ranges_used == 0`. Stored `clip[12]` and `clip[13]` are `+0`. Two calls write the same `command_hash`. An empty scene at any `thread_count > 0` matches that hash. `ranges_used` stays `0`.

`thread_count > 1` with sprites:

- Span `i` is a contiguous input interval. Let `base = sprite_count / ranges_used` and `extra = sprite_count % ranges_used`. The first `extra` spans contain `base + 1` sprites and the rest contain `base`.
- Workers pack keys for those spans. The same workers are reused across builds on the calling thread. The first such build starts them. They are joined when that thread exits.
- When the counting sort above applies and every angle compares equal to zero, each worker counts materials in its span. An exclusive prefix, taken in worker order, assigns the output slots. Worker `i` writes `out.instances` for its input sprites and no other slot. The bytes match the single-thread order.
- Otherwise, when the group count above applies, workers scan and count those bins, then write `out.instances` from the stored sine and cosine. They do not call the math library.
- Otherwise the caller counting-sorts or stable-sorts. Workers then write scratch for their sorted positions, and the caller copies that scratch into `out.instances`.
- `thread_count == 1` does not spawn. It runs the same writes on the caller.
- Light tile lists are built on the calling thread after the joins. 64 lights against a 1080p grid of 128 px tiles is small next to 100k sprites. The overlap test, the 16-light keep rule, and `clipped_lights` are specified with the build checks above.
- No atomics on the output. No job stealing that would change who writes which slot. A worker runs the same instance function the main thread would have run.
- The hash runs after the joins, on the caller. Workers do not hash.

Tile size is 128 pixels. `k_max_lights_per_tile` is 16. `k_max_directional_lights` is 4. `k_max_lights` is 256. `k_max_sprites` reserved by callers in tests is up to `1 << 20`. The 16-bit sequence caps draws at 65536 (sequences `0` through `65535`), not sprites. The keep rule and the overlap test are the build checks above. Equal intensity and equal `tie` keep the lower input index.

## ECS extraction

ECSFramework's public flow is `register_component`, `register_system`, `build`, then `update(dt)`. Headers live under `include/ecs/`. The umbrella is `<ecs/ecs.hpp>`. Names used here are the ones in that API: `ecs::World`, `ecs::WorldConfig`, `ecs::Entity`, `ecs::EPhase`, `ecs::EStatus`, `ecs::Result`, `ecs::SystemContext`, `ecs::Reads`, `ecs::Writes`, `ecs::Excludes`, `ecs::DependsOn`.

```cpp
ecs::World world(ecs::WorldConfig{});
world.register_component<rf::ecs::SpriteRenderer>();
world.register_component<rf::ecs::SceneBinding>();
world.register_system<rf::ecs::ExtractSprites>();
const ecs::EStatus built = world.build();
world.set_singleton(rf::ecs::SceneBinding{&scene});
const ecs::EStatus stepped = world.update(dt);
```

`register_component<T>()` `static_assert`s trivial copy and trivial destruction. `ComponentTraits<T>::name()` must be a real name. The default `"UNREGISTERED"` makes `register_component` return `InvalidComponent`, so `ECS_COMPONENT` (or `ECS_COMPONENT_SINGLETON`) is required even when the test calls `register_component` itself. `register_system<T>()` requires a default-constructible `T` with `void update(ecs::SystemContext&)`. `ECS_SYSTEM` supplies `ecs_name` and `phase`. Without `T::phase`, the phase is `EPhase::Update`. `build()` assigns dense `ComponentTypeId` and `SystemId` values by sorting registration names lexicographically. The first `update(dt)` calls `build()` when the world is not baked yet, and a later `update` does not rebuild. `register_component` / `register_system` after the first successful `build()` return `WorldNotBuilt`. The enumerator comment also mentions `update()` before bake; `update()` itself bakes when needed and does not return `WorldNotBuilt` for that case.

`update` returns `ecs::EStatus`. `last_status()` is not a copy of every return. It is the status for calls that do not return `EStatus` (`query` / `each` / a deferred flush), and the access or drain status `update()` publishes from a system slot. A successful frame sets it to `Ok`. `build()` records a cycle in `last_error()` and returns `CycleDetected` without assigning `last_status()`. An automatic `build()` inside `update()` does the same. `last_error()` is `""`, a cycle path, or a conflict message. A `DependsOn<>` cycle is `ecs::EStatus::CycleDetected` and `last_error()` is `"A -> B -> C -> A"`, starting at the lexicographically smallest name on the cycle.

`component_id<T>()` and `system_id<T>()` return `ecs::Result<ecs::ComponentTypeId>` and `ecs::Result<ecs::SystemId>`. `Result` is `ok(T)` / `err(EStatus, const char* message = "")`, with `has_value()`, `value()` (only when `has_value()`), `status()`, and `message()`. Before `build()`, `component_id` is `NotFound`. `state_hash()` is the ECS oracle described above. `alive(entity)` is false after `destroy`, and a second `destroy` of that pair returns `InvalidEntity`. `create()` never issues index `0`. The first generation of an index is `0`. Destroy increments the generation, and the next `create()` that reuses the index returns that new generation. The query visits live entities only. `set_singleton` before `build()` returns `InvalidComponent`, because the id does not exist yet. A second `build()` keeps singleton bytes.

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

`sprite_renderer.hpp` specializes `ecs::ComponentTraits<SpriteRenderer>` so `name()` is `"SpriteRenderer"` and `flags()` is `EComponentFlags::None`. That is the result of `ECS_COMPONENT(SpriteRenderer)`. The macro is not invoked in the header. It is ill-formed inside `namespace rf::ecs`, because the explicit specialization must be declared in a namespace that encloses `ecs`. `ECS_COMPONENT(rf::ecs::SpriteRenderer)` would register the name `"rf::ecs::SpriteRenderer"`, and access errors use the registered name (`"ExtractSprites read SceneBinding"`). The header `static_assert`s trivial copy and trivial destruction. There are no default member initializers. Value-initialization zeroes every field. Tests call `register_component` and do not repeat the macro.

`include/rf/ecs/scene_binding.hpp`

```cpp
struct SceneBinding
{
    rf::core::RenderScene* scene;
};
```

`scene_binding.hpp` specializes `ecs::ComponentTraits<SceneBinding>` so `name()` is `"SceneBinding"` and `flags()` is `EComponentFlags::Singleton`. That is the result of `ECS_COMPONENT_SINGLETON(SceneBinding)`, under the same constraint as `SpriteRenderer`. The header `static_assert`s trivial copy and trivial destruction. There is no default member initializer. Value-initialization stores a null `scene`.

`SystemContext` does not carry a caller pointer. A system is default-constructible and its only argument is `ecs::SystemContext&`. The context methods are `world()`, `dt()`, `frame()`, `each`, `create`, `destroy`, `add`, and `remove`. `RenderScene` is caller-owned storage, not an ECS component, so the Late system cannot see it unless the world holds a pointer. `SceneBinding` is that pointer, stored with `set_singleton` / `singleton` / `singleton_mut`, not on an entity. `singleton<T>()` and `singleton_mut<T>()` return `const T*` and `T*`. Both are null when the singleton is absent. `add<T>(entity)` on a singleton type returns `IsSingleton`. `set_singleton` on a type that is not a singleton returns `NotSingleton`. A second `set_singleton` replaces the previous bytes, so there is not a second binding to reject.

A singleton used as a query term matches nothing (`count() == 0`, `each` does not run). Outside a system, `last_status()` is `IsSingleton` and `last_error()` is `"IsSingleton"`. Inside a system, `update()` returns `IsSingleton` and `last_error()` is `"<SystemName> IsSingleton"`. `each` therefore does not take `SceneBinding`. The system reads `ctx.world().singleton<SceneBinding>()`. That call is a declared read: `SceneBinding` must be in `Reads` or `Writes`, or the pointer is null and `update()` returns `AccessConflict` with `last_error()` `"<SystemName> read SceneBinding"`. `singleton_mut` requires `Writes`. The pointer is not a sort key and is not part of `command_hash`. A declared read of a missing singleton is a null pointer and is not `IsSingleton`. The system writes nothing and returns.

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

Those members are what `ECS_SYSTEM(ExtractSprites, ecs::EPhase::Late)` expands to. The macro is not used. Inside `namespace rf::ecs`, the macro's `ecs::EPhase` looks up `rf::ecs`, not the ECSFramework namespace. The leading `::` names that namespace. `register_system` still reads `ecs_name`, `phase`, `Reads`, `Writes`, `Excludes`, and `DependsOn`.

`EPhase::Late` is the presentation phase. `DependsOn<>` stays empty until a transform system type exists. Gameplay writes run in `EPhase::Update`, which happens-before Late. `update` ignores `ctx.dt()`.

`ctx.each` is the query. The callable's parameters are the shape: the first parameter is `ecs::Entity`, a `const T` is a read, a mutable `T` is a write, and a query term `ecs::Exclude<T>` drops matches. The system's `using Excludes = ecs::Excludes<T>` is applied to `ctx.each` and to `ctx.world().query` on that world. `Reads` / `Writes` are the declared access, checked at runtime, not the `each` signature. Inside Late that is:

```cpp
ctx.each([&](ecs::Entity entity, const SpriteRenderer& sprite) { });
```

Iteration order is deterministic: entity index ascending within an archetype, archetypes by archetype id. Extraction writes the caller-owned columns and then orders that prefix by entity identity, so a later change to chunk order cannot change the scene.

`ecs::Entity` (`include/ecs/Entity.hpp`) is the public identity:

```cpp
struct Entity
{
    EntityIndex index = 0; // std::uint32_t. 0 is null and is never issued.
    EntityGeneration generation = 0; // std::uint32_t. The first life of an index is 0.
    constexpr bool is_null() const; // index == 0
    constexpr bool operator==(const Entity&) const noexcept = default;
    constexpr bool operator<(const Entity& other) const noexcept; // index, then generation
};

inline constexpr Entity kNullEntity{};
```

`World::create` / `alive` / `destroy` are the lifecycle. Destroy increments `generation`. The render-side tie-break copies `entity.index` then `entity.generation`. `operator<` is that same order. Do not sort by the entity object's address.

`include/rf/ecs/extract.hpp`

```cpp
rf::core::EStatus extract(::ecs::World& world, rf::core::RenderScene& scene);
```

`ExtractSprites::update` calls `extract` with the `RenderScene` from the singleton. A caller may also call `extract` after `world.update` returns. `update` reads `singleton<SceneBinding>()`. A null singleton or a null `scene` pointer writes nothing and returns. `update` ignores `ctx.dt()`. `update` is `void`, so `extract`'s status does not become the ECS frame status. The scene stays unchanged when `extract` fails, and a caller that needs the status calls `extract` directly.

`extract`:

- queries every enabled `SpriteRenderer` with `world.query<const SpriteRenderer>()`. A disabled entity stays alive and is not visited. Inside `ExtractSprites::update` that query is the system's declared read. Outside a system it is the same query
- writes the same columns `fill_sprites` would write for those field values, including `entity.index` and `entity.generation` in `batch_keys`. Position, size, uv, color, and angle bits are copied, including `-0` and non-finite values. `cos_angle` and `sin_angle` follow the sprite-column rule. `extract` does not validate materials or finiteness and does not build a `SpriteInstance`
- the calling thread calls `each_chunk` and records one run per callback: the column base, the run's entity array, the output offset, and the length. `ColumnSpan::stride()` is the step used to index that column. The walk does not read sprite fields. A chunk with a disabled row is several runs. The entity and column pointers stay valid until the next structural change on that world. The pass records no commands, so workers may read the runs after the walk returns
- workers then write every column for disjoint groups of those runs, including `cos_angle` and `sin_angle`. Each worker records whether its output span is ordered by `(entity_index, entity_generation)`. The group count is `min(hardware_concurrency, run count)`. A reported concurrency of 0 is one thread. One group is written on the caller. Angle 0 stores `cos_angle` 1 and `sin_angle` +0. The pair otherwise matches the sprite-column rule
- after the workers join, the caller compares the last key of each span with the first key of the next. When every span and every boundary is ordered, the prefix stays. Otherwise the caller permutes it to the order `std::stable_sort` would produce. The permute moves `cos_angle` and `sin_angle` with the angle
- does not read or write `camera` or the material arrays
- does not allocate the sprite columns. The run list is reused on the calling thread. A permute temporary may allocate when the prefix is not already ordered, and it is freed before return
- returns `OutOfCapacity` when the query count is greater than `sprite_capacity`, and leaves the scene unchanged. Capacity `0` rejects a query count of `1` before a null column is considered
- returns `InvalidArgument` when the query count is greater than 0 and a column is null, in the `fill_sprites` order, and leaves the scene unchanged
- returns `Ok` and sets `sprite_count` to 0 when the query is empty. It does not write sprite elements
- returns `Ok` and sets `sprite_count` to the query count after a successful write. Elements at indexes greater than or equal to that count are left unchanged

Outside `update`, structural changes inside `query().each()` are deferred until the outermost iteration returns. Extraction only reads, so it records no commands. A stale entity is not visited. A test destroys an entity, recycles the index with a new generation, and checks that the tie key uses the new generation.

## Lighting

Compared approaches:

Forward, with CPU tile culling. Each sprite samples albedo and normal and shades the lights in its screen tile, plus the global directional list and the ambient term. Opaque and blended sprites share that path. Culling is a deterministic CPU loop. GL 4.1 is enough.

Deferred 2D G-buffer. The geometry pass writes albedo, normal, and material to render targets. A lighting pass shades in screen space. Many lights are cheaper. Blended sprites do not belong in a G-buffer, and blended sprites are the common 2D case, so a deferred renderer still keeps a forward pass. It also costs extra bandwidth, which is the usual 2D limit on integrated GPUs.

Recommendation: forward plus CPU tile culling. Deferred is the wrong default for blended sprites, and it needs more of GL than a 4.1 forward shader does. Revisit only if an opaque-heavy scene has thousands of lights.

The fragment shader reconstructs a tangent basis from the sprite's 2D rotation (the matrix columns), samples the normal map as a linear texture, renormalizes, and evaluates Lambertian response in linear color. Directional and point lights use that normal. Spot lights use it too, with an inner and outer cone. Ambient ignores the normal.

The builtin vertex and fragment shaders are GLSL 410 core. The draw is `glDrawArraysInstanced` of a triangle strip. The four corners are a unit quad in `gl_VertexID` order: `(-0.5, -0.5)`, `(0.5, -0.5)`, `(-0.5, 0.5)`, `(0.5, 0.5)`. That is the center pivot. Y is up. The instance stride is the 56-byte `GpuSpriteInstance`. Locations `0..2` are `vec4` and location `3` is a `vec2` (`color_b`, `color_a`), divisor 1. Offsets are multiples of 4. World position is `column0 * local.x + column1 * local.y + translation`, then `rf_clip`, the column-major matrix, with `z = 0` and `w = 1`. UV interpolates `uv_rect` across the quad with `v` up. The tangent is `(world_xx, world_yx)` and the bitangent is `(world_xy, world_yy)`. A zero-length column is replaced with `(1, 0)` or `(0, 1)` before normalize.

The normal sample is decoded from `[0, 1]` to `[-1, 1]`. A zero-length result becomes `(0, 0, 1)`. The world normal is `(tangent * n.x + bitangent * n.y, n.z)`, normalized the same way. Albedo is sampled on unit 0. An empty albedo handle binds a device-owned 1×1 linear white texel. The normal map is unit 1 and is required. `Rgba8Srgb` is `GL_SRGB8_ALPHA8`, so the sampler returns linear and the shader does not decode again. `Rgba8Unorm` and `Rgba8Normal` stay linear. Sprite `color` is a linear multiplier. Alpha is `albedo.a * color.a`. `alpha_cutoff > 0` discards when alpha is below it.

Lights are evaluated at `z = 0`. `direction` is the direction light travels. The direction toward the light is its negation. `k_max_directional_lights` is 4. One tile holds at most `k_max_lights_per_tile` (16) point or spot lights. The scene holds at most `k_max_lights` (256). More than one ambient is `InvalidArgument`. More than four directional lights, or more than 256 lights, is `OutOfCapacity`. A stream with `tile_count == 0` still rejects a seventeenth point or spot as `OutOfCapacity`, because that flat list is what the shader loops. A stream with a tile grid does not apply that flat cap. The build drops overflow per tile instead of failing.

- Ambient adds `color * intensity` and ignores the normal. Zero ambient lights add black.
- Directional `L` is the normalized negation of `(direction_x, direction_y, 0)`. A zero direction is `InvalidArgument`. The term is `color * intensity * max(dot(N, L), 0)`.
- Point `L` is the normalized vector from the fragment to `(position_x, position_y, 0)`. Distance `0` uses `L = (0, 0, 1)` and attenuation `1`. Otherwise attenuation is `saturate(1 - distance / range)` squared. `range <= 0` is `InvalidArgument`.
- Spot uses the point term, then a cone around its travel direction. `inner_angle` and `outer_angle` are half-angles in radians. `inner_angle < 0` or `outer_angle < inner_angle` is `InvalidArgument`. `cos_theta` is the dot of the normalized vector from the light to the fragment with the travel axis. Equal angles are a hard edge (`1` when `cos_theta >= cos(outer)`, else `0`). A wider outer uses `saturate((cos_theta - cos(outer)) / (cos(inner) - cos(outer)))`. Distance `0` contributes nothing.

A non-finite light field, in struct order after the type, is `InvalidArgument`. A type other than the four named values is `InvalidArgument`. `color * intensity` must stay finite. The shader color is premultiplied by intensity on the CPU.

Output is `albedo.rgb * color.rgb * (ambient + lights)`. Premultiplied blend multiplies that rgb by alpha in linear space. Opaque and alpha blend write straight rgb. The blend func is applied at the draw: opaque disables blend, alpha is source alpha over one-minus-source, premultiplied is one over one-minus-source. The pipeline's stored blend selects the func. The material's `alpha_cutoff` is the discard. When the draw framebuffer's color encoding is `GL_SRGB`, the shader writes linear and `GL_FRAMEBUFFER_SRGB` is enabled. Otherwise the shader encodes IEC 61966-2-1 (`0.0031308`, `12.92`, `1.055`, `1/2.4`) and that enable stays off. Alpha is not encoded. Channels are clamped to `[0, 1]` before the encode. Dither stays off for the draw so an 8-bit target is not noisy. Scissor, depth test, and cull face are disabled for the draw and restored. The color mask is set true and restored.

`submit` with `draw_count > 0` checks, after the clear-channel checks and before any GL call. The first failure returns. `draws` is not read until the viewport and the light list have been accepted, so a rejected stream does not dereference it.

1. `draws == nullptr` is `InvalidArgument`.
2. `viewport_width == 0` or `viewport_height == 0` is `InvalidArgument`. Any viewport edge that does not fit in `GLint` is `InvalidArgument`.
3. A non-finite `camera.clip` element, index `0` through `15`, is `InvalidArgument`.
4. `light_count > k_max_lights` is `OutOfCapacity`. `light_count > 0` and `lights == nullptr` is `InvalidArgument`. Each light is then checked in order. The second ambient is `InvalidArgument`. The fifth directional is `OutOfCapacity`. When `tile_count == 0`, the seventeenth point or spot is `OutOfCapacity` and `tiles` is not read. When `tile_count > 0`, `tiles == nullptr` is `InvalidArgument`. `tiles_x == 0` or `tiles_y == 0` is `InvalidArgument`. A product that overflows `uint32_t`, or that is not `tile_count`, is `InvalidArgument`. `tiles_x` must be `ceil(viewport_width / 128)` and `tiles_y` must be `ceil(viewport_height / 128)`. Each tile `count` above 16 is `InvalidArgument`. An index at or past `light_count`, or an index whose light is not point or spot, is `InvalidArgument`. The flat 16-light cap is not applied.
5. `material_count > 0` and `materials == nullptr` is `InvalidArgument`.
6. `instance_count > 0` and `instances == nullptr` is `InvalidArgument`.
7. For each draw, in order: a `first_instance + instance_count` that overflows or passes `instance_count` is `InvalidArgument`.
8. `instance_count >` the device instance capacity, or an instance stride of 56 bytes that does not fit the buffer size, is `OutOfCapacity`.
9. For each draw: a material index outside `material_count`, or a generation other than `1`, is `StaleHandle`. `normal.generation == 0` is `InvalidArgument`. A normal texture that is not live is `StaleHandle`. An albedo whose generation is not `0` and is not live is `StaleHandle`. A pipeline that is not live is `StaleHandle`.
10. No frame fence is open is `InvalidArgument`. Draws upload into the newest open epoch's instance buffer. `draw_count == 0` does not need a frame.

A null loader pointer this call needs is `BackendFailure`. That includes `glBufferData`, `glMapBufferRange`, `glUnmapBuffer`, `glFenceSync`, `glClientWaitSync`, and `glDeleteSync` when `draw_count > 0`. GL object creation for the quad vertex array, the per-slot instance buffers, the white albedo, and the tile-light texture runs after these checks and before the clear. A failure there leaves the framebuffer unchanged. The clear then runs as below. The instance upload from Batching runs after the clear and before the draws, and only when `instance_count > 0`. A non-finite field in `[0, instance_count)` is `InvalidArgument` and the clear may already be stored. Uniform locations are read once per pipeline. Camera, light, tile, and viewport uniforms are set when the program changes. A tile texture whose size is unchanged is replaced with `glTexSubImage2D`. Each draw sets its alpha cutoff, binds a material texture only when that name changed, points the instance attributes at `first_instance`, and draws `instance_count` instances. `instance_count == 0` on a draw issues no draw call. The GL draw count is the number of commands with a positive `instance_count`. When every command is non-empty, that equals `draw_count`. A GL failure during a draw is `BackendFailure`. The clear may already be stored. `submit` does not modify the stream.

`tile_count == 0` leaves the fragment on the flat point list of at most 16. `tile_count > 0` makes the fragment shade the lights stored for its screen tile and not the flat list. The tile is `(int(gl_FragCoord) - viewport_origin) / 128`, clamped to the grid, at index `ty * tiles_x + tx`. The texture is `GL_RGBA32F`, width `1 + 16 * 3`, height `tile_count`, sampled with `texelFetch`. Texel `(0, tile)` stores `count` in `r`. Texel `1 + slot * 3` is position `(x, y, range, spot flag)`, the next is premultiplied color, and the next is `(direction_x, direction_y, inner_angle, outer_angle)`. The spot flag is `1` for a spot and `0` for a point. Empty slots are not fetched. The shade of each fetched light is the point and spot formula above, in stored index order. Ambient and directional lights stay in their global uniforms. A tiled draw and an untiled draw of the same pixels match within the 1-level golden tolerance when every light that affects those pixels is kept in the tile. Dropped lights are not part of that comparison.

## GL loader

`tools/gen_gl_loader.py` reads the pinned Khronos registry and emits `src/gl/generated/gl_functions.hpp` and `src/gl/generated/gl_functions.cpp`. Those generated files are committed. Configure and build do not run the script and do not download the registry. The script is run by hand when the pinned surface changes:

```sh
python3 tools/gen_gl_loader.py
```

`--out DIR` writes the two files there instead of `src/gl/generated/`. Two runs with the same pin write the same bytes. Regeneration needs `clang-format` on `PATH` so the emitted sources match `.clang-format`. The build does not need Python or `clang-format`.

The registry input is committed under `tools/khronos/` so a re-run needs no network. `tools/gl_loader.lock` records, for each file, the upstream URL, the SHA-256, and the local path. The script checks those hashes and refuses to emit on a mismatch. It does not fetch. The pin is OpenGL-Registry commit `1cdd228e34966dd6b95bd203e9f84faba0f371a1`. The files are Apache-2.0.

| Local file | What it supplies |
| --- | --- |
| `tools/khronos/gl.xml` | OpenGL commands |
| `tools/khronos/glx.xml` | `glXCreateContextAttribsARB` |
| `tools/khronos/wgl.xml` | `wglCreateContextAttribsARB` |

`glXCreateContextAttribsARB` and `wglCreateContextAttribsARB` are not in `gl.xml`. The loader still needs them, so the generator reads the GLX and WGL registries as well as `gl.xml`.

Reasons:

- The build stays hermetic. A machine without Python or without network access still compiles.
- The set of entry points is a diff a reviewer can read.
- `command_hash` does not depend on a generator running at build time.

The loader is not a public header. `include/rf/rf.hpp` does not include it. It lives in `namespace rf::gl`.

It loads every command that remains in the OpenGL 4.1 core profile: API `gl`, versions 1.0 through 4.1, requirements with no profile or profile `core`, after removals with profile `core`. Compatibility-only commands are not loaded. It also loads the extension required to create a 4.1 core context on the platform being compiled: `glXCreateContextAttribsARB` on Linux, `wglCreateContextAttribsARB` on Windows. It does not load 4.2 or newer commands, and it does not load any other extension. A 4.3 name such as `glDispatchCompute` is not declared. `glCreateShader` is declared.

The header does not include Win32, X11, or OpenGL headers. Platform context-creation parameters that are pointers (`Display*`, `GLXFBConfig`, `GLXContext`, `HDC`, `HGLRC`) are `void*` in this header. `Bool` is `int`. The registry signatures are checked by the generator before those opaque types are emitted.

```cpp
namespace rf::gl
{
    constexpr std::uint32_t k_gl_function_count;

    using ProcAddress = void* (*)(const char* name);

    EStatus load_functions();
    EStatus load_functions(ProcAddress get_proc);
}
```

`k_gl_function_count` is the number of entry points this platform loads (the 4.1 core commands plus the one context-creation command). Each entry point is an `extern` function pointer in `namespace rf::gl`, named with the registry name (`glCreateShader`). The pointers start null. `load_functions` does not throw.

`load_functions()` checks, in order:

1. No current context is `Unsupported`. Linux uses `glXGetCurrentContext()`. Windows uses `wglGetCurrentContext()`. Pointers are unchanged. No entry point is queried.
2. Otherwise it loads through the platform getter and uses the checks below.

`load_functions(get_proc)` checks, in order:

1. `get_proc == nullptr` is `InvalidArgument`. Pointers are unchanged. `get_proc` is not called.
2. Names are queried in ascending order: the 4.1 core commands, then the platform context-creation command. The first null address is `Unsupported`. Pointers are unchanged. Later names are not queried.
3. On success every required pointer is stored, then the function returns `Ok`.

A later success replaces the pointers. A later failure leaves the previous pointers in place.

Linux resolves every name with `glXGetProcAddress`, including OpenGL 1.0 and 1.1. Windows tries `wglGetProcAddress` first. A null return or a failure sentinel (`1`, `2`, `3`, or `-1`) falls through to `GetProcAddress` on `opengl32.dll`, which is where OpenGL 1.0 and 1.1 entry points are exported. If that is also null, the entry point is missing.

## Testing

GoogleTest is pinned by URL and hash in the root `CMakeLists.txt` (v1.15.2). It is not installed.

Core tests build a `RenderScene` in memory and compare the command stream and `command_hash`. They do not open a window. Required cases include 0 sprites, 1 sprite, many sprites, a full capacity, a stale material handle, an empty scene, non-finite floats, `-0` versus `+0`, and `CommandBuild.one_thread_matches_n_threads`. The empty scene is the oracle in the threading section, not a default zero camera. `CommandBuild.one_thread_matches_n_threads` builds one scene of more than 8 sprites at `thread_count` 1 and at 8, and again at 2, 3, 7, 9, 17, 18, and 64, including more threads than sprites. A second pair runs after further allocations. Command bytes match. `ranges_used` is compared on its own. `thread_count == 0` stays `InvalidArgument` and does not read the scene.

ECS tests build an ECSFramework `World`, run Late, and compare `command_hash` to a scene filled by hand from the same sprites. Required cases include an empty world, an empty query, one entity, many entities, a stale entity id reused with a new generation, and a `DependsOn<>` cycle (`ecs::EStatus::CycleDetected`, with `last_error()` the path). The 1-vs-N test is repeated on extraction when extraction itself is parallel. v1 extraction sorts on the caller, so the mandatory thread test is the Core build test. A world-level test still compares `state_hash()` at `thread_count` 1 and N.

Backend tests create an offscreen GL 4.1 core context and read pixels with `glReadPixels`. Window tests open a hidden window, `poll`, and `destroy`. They run when a display is available. On Linux that is `DISPLAY` or Xvfb. When `DISPLAY` is unset they skip, and a window create with no display returns `BackendFailure` rather than aborting. Window tests do not create a GL context. The context test creates a 64 by 64 offscreen context, calls `make_current`, and reads `glGetString(GL_VERSION)` and `GL_RENDERER`. It does not read pixels. A context create with no display returns `BackendFailure`. When the display is unset, or a 4.1 core context cannot be created, that success test skips. `LIBGL_ALWAYS_SOFTWARE=1` asks Mesa for llvmpipe. The test then requires `llvmpipe` in `GL_RENDERER`.

The loader test runs the generator twice and compares the bytes. It reads the generated header: `glCreateShader` is present and a 4.3-only name (`glDispatchCompute`) is not. A null getter is `InvalidArgument`. A missing entry point is `Unsupported` and does not change pointers. With no current context, `load_functions()` is `Unsupported`. That case does not need a display. After `make_current` on the 64 by 64 offscreen context, `load_functions()` is `Ok` and `glCreateShader` creates a vertex shader. That success path skips when the display is unset or a 4.1 core context cannot be created. `LIBGL_ALWAYS_SOFTWARE=1` still requires `llvmpipe` in `GL_RENDERER`.

Device tests construct a `GlDevice` on that same offscreen context after `load_functions`. Argument checks (a zero-size texture, a bad enumerator, capacity 0, a stale handle, `frames_in_flight` of 0 and of 5, an uninitialized `submit`, a non-finite clear, a null draw list, a zero viewport on a draw, a missing normal, a bad light, a null clear loader pointer) do not need a display. Create, upload, write, shader compile or link, clear readback, and shaded readback tests skip when the display is unset or a 4.1 core context cannot be created. `LIBGL_ALWAYS_SOFTWARE=1` still requires `llvmpipe` in `GL_RENDERER`. A second destroy of the same handle is `StaleHandle`. `glGetError` is clear after `Ok`. A compile or link failure is `BackendFailure` and deletes every shader and program name from that attempt.

Linux, verified on the development VM (Mesa 25.2.8, llvmpipe LLVM 20.1.2):

- Create a GLX pbuffer (`GLX_PBUFFER_BIT`, 4.1 core via `glXCreateContextAttribsARB`). No window is mapped. EGL is not used.
- The pbuffer needs an X display. On this VM `DISPLAY=:1` already works with `LIBGL_ALWAYS_SOFTWARE=1`. With `DISPLAY` unset, `XOpenDisplay` fails. Start `Xvfb` and point `DISPLAY` at it when that happens.
- Mesa may report `4.5 (Core Profile)` for a 4.1 request. Accept any core context whose version is at least 4.1, and only call 4.1 entry points.

A clear-color test is exact on any renderer. The committed golden is `tests/gl/golden/clear_4x4.rgba`: ASCII, first line `4 4`, then one pixel per line as decimal `R G B A`. It is a 4 by 4 solid clear of `(0, 0.25, 0.5, 1)`, so every pixel is `0 64 128 255`. Those bytes are the 8-bit clear value from the `submit` section. The test binds a `GL_RGBA8` framebuffer object of that size on the offscreen context, calls `submit` with a clear-only stream, and `glReadPixels` matches the file on every channel. Tolerance for this clear is 0. `0` and `1` read back as `0` and `255` from the default framebuffer as well, at any channel size. A fractional clear of the default framebuffer is compared only when that buffer is 8 bits per channel.

A shaded golden image runs only when `GL_RENDERER` contains `llvmpipe`. Otherwise the test `GTEST_SKIP`s after the clear-color check, so a different GPU does not fail a llvmpipe image and does not count as a pass of that image. Channel tolerance for the llvmpipe golden is 1 level in 8-bit RGBA. That tolerance is not a hash. The hash remains the CPU stream. The shaded tolerance does not apply to a clear.

The shaded files are ASCII, same layout as the clear golden: first line `width height`, then one pixel per line as decimal `R G B A`, `glReadPixels` order (bottom row first, left to right). They were written from the formula in the Lighting section, not captured as an unknown blob. `tests/gl/golden/sprite_1x1.rgba` is the center pixel of one full-frame sprite. The camera center is `(1/16, 1/16)`, `half_extent_y` and `aspect` are `1`, the viewport is `1×1`, and the clear is `(0, 0, 0, 0)`. The sprite is at the origin, size `2×2`, rotation `0`, scale `1`, UV `(0, 0, 1, 1)`, color white. Albedo is `1×1` `Rgba8Unorm` white. The normal map is `1×1` `Rgba8Normal` `(128, 255, 128, 255)`, tangent-space `(0, 1, 0)`. One directional light travels `(0, -1)`, color red, intensity `1`. The world normal is `+Y`, so `N·L` is `1` and the linear color is `(1, 0, 0)`. The `RGBA8` target is not sRGB, so the encode stores `255 0 0 255`. The camera offset keeps that pixel's center off the quad diagonal. It does not change a directional result.

`tests/gl/golden/sprite_4x4.rgba` is the same light, albedo, and normal on a `4×4` target. The camera is centered at the origin with the same extents and a `4×4` viewport. The sprite center is `(0, 0.5)`, size `2×1`, so a center pivot covers world `y` in `[0, 1]` and `x` in `[-1, 1]`. Pixel centers are `(i + 0.5) / 2 - 1`. Rows 0 and 1 (`y` `-0.75` and `-0.25`) stay the clear `(0, 0, 0, 0)`. Rows 2 and 3 are the shaded red. That image is the y-up, center-pivot check. A `(0, 0, 1)` normal against the same light is darker (`N·L` is `0`). Both files were checked with `glReadPixels` on llvmpipe (`LIBGL_ALWAYS_SOFTWARE=1`, Mesa on this VM). A difference of one 8-bit level still passes. Point and spot pixels use the same formula in the test and the same tolerance. They are not extra files. A tiled point-and-spot draw is compared to that same untiled formula. The scene keeps every light that affects the read pixels, including a light on a tile edge and a spot whose cone covers the sprite. An off-screen light and a spot aimed away from the sprite are in the list the CPU formula sums and contribute `0` at those pixels. The tiled image matches within one 8-bit level. That comparison is not a second golden file.

Eight sprites on an `8×1` target are the instanced-submit check. The camera is centered, `half_extent_y` is `0.5`, `aspect` is `8`, and the clear is black. Each sprite is `0.9×0.9`, centered on one pixel, so the eight quads do not share a pixel center. Albedo is white, the normal faces `+Y`, and one white directional light travels `(0, -1)`. Sprite color is the shaded result. Four sprites use material 0 and four use material 1, so `build_commands` emits two batches and the GL draw count is 2. Eight sprites that share a material emit one batch and one draw. The reference draws each sprite by itself into a cleared target and keeps that sprite's pixel. The instanced image is one submit of the batched stream. On llvmpipe the two images match within one 8-bit level. That comparison is not a new golden file. `command_hash` is unchanged by `submit`. A command with `instance_count == 0` adds no draw. A stream whose `instance_count` equals the device capacity uploads `instance_count * 56` bytes. One more instance is `OutOfCapacity` and does not upload. With two frames in flight, epoch 2 reuses slot 0 only after epoch 0's CPU fence completes. Instance bytes use a separate ring of three buffers. A submit waits only on the fence of the buffer it is about to rewrite. The pixels are the later stream.

Linux clear tests use the GLX pbuffer and, for the committed image, an RGBA8 framebuffer object. Windows golden tests will use a hidden window and an FBO. They are compiled under MSVC and run on a Windows machine. They are not run here.

## Performance

The budgets below are desktop targets. The harness records them and does not fail a run that is slower. `std::chrono` stays out of the libraries. The harness is a separate executable, so it may read the clock.

| Scene | Budget |
| --- | --- |
| 100000 sprites, 8 materials, 64 point lights, one directional light, 1920x1080, all visible | `build_commands` median ≤ 2 ms at 8 threads, after 10 warmup iterations and 50 samples |
| The same scene on the GPU, forward tiled, discrete GPU | frame median ≤ 4 ms, timer query, not llvmpipe |
| Draw count for that scene, one layer | 8 instanced draws (one per material) plus the clear |

`rf_perf` is that harness. CMake option `RF_BUILD_PERF` defaults to ON. The executable is not a GoogleTest. `ctest` runs `rf_perf_smoke` as `rf_perf --sprites 8 --warmup 1 --samples 2`. That default reports both scenes below. The smoke checks the exit code and the line `scenes_reported best realistic`. It does not compare milliseconds to the table. `-DRF_BUILD_PERF=OFF` omits the executable and the smoke test.

The default run reports both scenes at `--sprites 100000`, `--warmup 10`, `--samples 50`. `--scene best`, `--scene realistic`, or `--scene both` selects one or both. `--threads` is N. The default N is `std::thread::hardware_concurrency`, or 1 when that value is 0. The harness times `build_commands` at `thread_count` 1, 4, 8, and N. A count that is already in that set is not timed twice. `--submit-warmup` and `--submit-samples` default to the CPU warmup and sample counts. Each scene report prints `scene`, the host name, the CPU model, the CPU count, median and p95 milliseconds, `draw_count`, `clipped_lights`, `ranges_used`, and `command_hash` as 16 lowercase hex digits.

Each sample times the call only. The clock is `std::chrono::steady_clock`. Samples are sorted ascending. An odd count's median is the middle sample. An even count's median is the mean of the two middle samples. The p95 value is the sample at index `(count * 95 + 99) / 100 - 1`, which is `ceil(0.95 * count) - 1`.

CPU times are the numbers to compare across machines. `gpu_budget_applies` is 0 when `GL_RENDERER` contains `llvmpipe` or when submit did not run. A llvmpipe submit time is not the 4 ms budget.

`command_hash` is compared with the 1-thread hash on every warmup and every sample, at 1, 4, 8, and N. A mismatch exits non-zero. `submit` leaves the hash unchanged. `draw_capacity`, `instance_capacity`, and `tile_capacity` are reserved before the first build and stay unchanged after every build, including one further build after the samples. On the best-case scene, `draw_count` is `min(8, sprite_count)` when `sprite_count > 0`, and 0 when there are no sprites. `ranges_used` is `min(thread_count, sprite_count)` when there are sprites, and 0 otherwise.

Scene generation is a pure function of the sprite count and the scene name. It does not call `rand` and it does not read a clock. The camera, the viewport, and the lights below are shared. `--scene best` is the table's scene.

The camera is fixed. Center `(0, 0)`, `half_extent_y` 540, `aspect` `1920/1080`, viewport origin `(0, 0)`, viewport `1920×1080`, clear `(0, 0, 0, 0)`. `half_x` is `540 * aspect`. Every sprite center lies in that view, and each quad is smaller than its cell, so the sprites are all visible.

Columns are the smallest `c >= 1` with `c * c * 9 >= sprite_count * 16`, and `c` is at most `sprite_count`. Rows are `ceil(sprite_count / columns)`. Sprite `i` is column `i % columns` and row `i / columns`. The cell splits the view by those counts. The sprite sits on the cell center. `width` and `height` are half the cell. `scale_x` and `scale_y` are 1. `rotation` is 0. `uv_rect` is `(0, 0, 1, 1)`. `color` is `(1, 1, 1, 1)`. `layer` is 0. The material index is `i % 8` and the generation is 1. A count below 8 leaves the higher materials unused, so the draw count equals the number of used materials.

The eight materials are `Opaque` with `alpha_cutoff` 0. Material `i` stores albedo `TextureHandle{i, 1}` and normal `TextureHandle{8 + i, 1}`. With a display, the device creates those textures in that order: eight `1×1` `Rgba8Unorm` white texels `(255, 255, 255, 255)`, then eight `1×1` `Rgba8Normal` texels `(128, 128, 255, 255)`. The issued handles are those values. The first pipeline is `Opaque`, so its handle is `{0, 1}`, the blend slot `build_commands` writes. `frames_in_flight` is 2. `instance_capacity` is the sprite count. Each submit uses the next of three instance buffers and waits on that buffer's fence from three submits earlier. The harness closes the CPU frame `frames_in_flight` epochs behind before it opens the next, outside the submit timer.

Lights do not scale with the sprite count. Index 0 is directional, direction `(0, -1)`, color `(1, 1, 1)`, intensity 1, tie 0. Indices 1 through 64 are point lights on an 8×8 grid of cell centers in the same view, range 400, color `(1, 1, 1)`, intensity `1 + (index - 1) * 0.01`, tie `index`. The tile grid is `ceil(1920 / 128)` by `ceil(1080 / 128)`.

`--scene realistic` uses the same grid, camera, and lights, with 32 materials. Indices 0 through 15 are `Opaque`. Indices 16 through 31 are `Alpha`, so the build uses pipelines 0 and 1. Alpha is pass 1 and sorts after every opaque sprite. Within a batch the order is entity index, then generation. There is no depth sort. Layers are 0 through 7. `draw_count` is the number of distinct `(layer, material)` pairs, at most 256.

Attributes come from xorshift32, seed `0x6D2B79F5`. The step is `x ^= x << 13`, `x ^= x >> 17`, `x ^= x << 5`, all `uint32`. For sprite `i` before the shuffle, placement is the best-case grid of `i`, then `material = next % 32`, `layer = next % 8`, `word = next`. Rotation is 0 when `(word & 1) == 0`. Otherwise it is `((word % 359) + 1)` degrees times `std::numbers::pi_v<float> / 180`. About half the sprites are rotated. Fisher-Yates then swaps from the end: `j = next % (i + 1)`. Entities are created in that shuffled order. `extract` then orders by entity index, so `lo` is non-decreasing and the group count applies. The array is not in sort-key order. The same count produces the same scene.

Sprites live on an ECS world and are written into the scene columns by `rf::ecs::extract`. The world registers `SpriteRenderer`, its `thread_count` is 1, and `max_entities` is `sprite_count + 1`. The timed extract is that call. Materials and lights are already on the scene extract writes into. `build_commands` then runs on that scene. The stream's `materials` pointer is the scene material array. `build_commands` does not set that pointer.

Submit opens an offscreen GL 4.1 core context at `1920×1080`, calls `begin_frame(0)` once, and times `submit`. With no display, submit is skipped, the CPU sections still run, and the process can still exit 0. A display that cannot create the context is a failure.

Proposed caps, used by those budgets: 256 lights, 16 lights per tile, 4 directional lights, tile 128 px, 2 frames in flight.

## Decisions locked here

- Namespaces `rf`, `rf::core`, `rf::ecs`, `rf::gl`, `rf::platform`. Platform code ships inside `Rendering.Backend.OpenGL`.
- OpenGL 4.1 core only, including the upload path. No persistent mapping.
- Forward lighting with CPU tile culling. Not a deferred G-buffer.
- Generated GL loader sources are committed. The generator does not run at build time. The pinned inputs are `tools/khronos/gl.xml`, `glx.xml`, and `wgl.xml`, with URL and SHA-256 in `tools/gl_loader.lock`. A missing entry point is `Unsupported`.
- Linux offscreen tests use a GLX pbuffer and llvmpipe, with Xvfb when there is no display.
- Handles are index plus generation. Generation 0 is empty for a GPU or material handle.
- `ecs::Entity` tie-break fields are `index` then `generation`. `is_null()` is `index == 0`. Index 0 is never issued. The first generation of an index is 0. `kNullEntity` is `{0, 0}`.
- The caller owns `RenderScene` and `CommandStream` storage. Scene sprites are six columns: position, size, rotation (`angle` plus `cos_angle` and `sin_angle`), uv, color, and batch key.
- Pivot is the sprite center. World and window are y-up. A missing normal map is `InvalidArgument`. Spot lights stay in the v1 forward shader.
- The orthographic clip matrix is column-major, y-up, near `-1`, far `1` (`clip[10] == -1`). A non-zero viewport extent is validated and is not a matrix term. `camera_matrices` returns `EStatus` and writes `CameraMatrices`.
- `command_hash` is FNV-1a 64 over the canonical stream, on the calling thread. It does not call `World::state_hash()`. `ranges_used` is not part of that hash.
- `GpuSpriteInstance` is 14 floats (56 bytes). The draw pipeline index is the blend slot: `Opaque` 0, `Alpha` 1, `Premultiplied` 2.
- `thread_count == 1` fills instances on the caller and does not spawn. A greater count packs keys on `ranges_used` workers. A counting-sort scene, including one with at most 64 `(pass, layer, pipeline)` groups, writes `out.instances` from those workers using the stored sine and cosine. Every remaining scene sorts on the caller, fills scratch, and copies it. The caller hashes. `ranges_used` is `min(thread_count, sprite_count)` when there are sprites.
- ECSFramework pin `5a3c92a2fe10d609532456c2f3bb6b3c86c5eb42`, target `ECSFramework::ECSFramework`, via `add_subdirectory`. `Rendering.ECS` always links that alias.
- `SceneBinding` stays, as a singleton, and is listed in `ExtractSprites`'s `Reads`. `singleton<T>()` returns `const T*`. `SystemContext` has no caller pointer.

## Open questions

1. Confirm v1 creates its own windows and does not adopt a foreign `HWND` or X window.
