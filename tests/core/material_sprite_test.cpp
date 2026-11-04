#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <rf/rf.hpp>
#include <type_traits>

static_assert(std::is_same_v<std::underlying_type_t<rf::core::EBlendMode>, std::uint8_t>);
static_assert(std::is_trivially_copyable_v<rf::core::MaterialDesc>);
static_assert(std::is_trivially_destructible_v<rf::core::MaterialDesc>);
static_assert(std::is_trivially_copyable_v<rf::core::SpriteInstance>);
static_assert(std::is_trivially_destructible_v<rf::core::SpriteInstance>);
static_assert(std::is_trivially_copyable_v<rf::core::SpritePosition>);
static_assert(std::is_trivially_destructible_v<rf::core::SpritePosition>);
static_assert(std::is_trivially_copyable_v<rf::core::SpriteSize>);
static_assert(std::is_trivially_destructible_v<rf::core::SpriteSize>);
static_assert(std::is_trivially_copyable_v<rf::core::SpriteRotation>);
static_assert(std::is_trivially_destructible_v<rf::core::SpriteRotation>);
static_assert(std::is_trivially_copyable_v<rf::core::SpriteUv>);
static_assert(std::is_trivially_destructible_v<rf::core::SpriteUv>);
static_assert(std::is_trivially_copyable_v<rf::core::SpriteColor>);
static_assert(std::is_trivially_destructible_v<rf::core::SpriteColor>);
static_assert(std::is_trivially_copyable_v<rf::core::SpriteBatchKey>);
static_assert(std::is_trivially_destructible_v<rf::core::SpriteBatchKey>);
static_assert(std::is_trivially_copyable_v<rf::core::RenderScene>);
static_assert(std::is_trivially_destructible_v<rf::core::RenderScene>);

// Replaces the global allocator so a fill that grows a container is visible.
std::uint32_t g_heap_allocations = 0;

void* operator new(std::size_t size)
{
    ++g_heap_allocations;

    if (size == 0)
    {
        size = 1;
    }

    void* const ptr = std::malloc(size);

    if (ptr == nullptr)
    {
        std::abort();
    }

    return ptr;
}

void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

void operator delete[](void* ptr) noexcept
{
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

void operator delete[](void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

namespace
{
    rf::core::MaterialDesc material_with(std::uint32_t normal_index,
                                         rf::core::EBlendMode blend,
                                         float cutoff,
                                         std::uint32_t albedo_index)
    {
        rf::core::MaterialDesc desc{};
        desc.blend = blend;
        desc.alpha_cutoff = cutoff;

        if (albedo_index != 0)
        {
            desc.albedo = rf::core::TextureHandle{albedo_index, 1};
        }

        desc.normal = rf::core::TextureHandle{normal_index, 1};
        return desc;
    }

    void expect_same_material(const rf::core::MaterialDesc& actual,
                              const rf::core::MaterialDesc& expected)
    {
        EXPECT_EQ(actual.albedo, expected.albedo);
        EXPECT_EQ(actual.normal, expected.normal);
        EXPECT_EQ(actual.blend, expected.blend);
        EXPECT_EQ(actual.alpha_cutoff, expected.alpha_cutoff);
    }

    rf::core::SpriteInstance sprite_with_marker(std::uint32_t index)
    {
        rf::core::SpriteInstance sprite{};
        sprite.x = static_cast<float>(index) + 0.5f;
        sprite.y = -static_cast<float>(index);
        sprite.rotation = 0.125f;
        sprite.scale_x = 2.0f;
        sprite.scale_y = 3.0f;
        sprite.width = 4.0f;
        sprite.height = 5.0f;
        sprite.uv_rect[0] = 0.1f;
        sprite.uv_rect[1] = 0.2f;
        sprite.uv_rect[2] = 0.3f;
        sprite.uv_rect[3] = 0.4f;
        sprite.color[0] = 0.25f;
        sprite.color[1] = 0.5f;
        sprite.color[2] = 0.75f;
        sprite.color[3] = 1.0f;
        sprite.layer = index + 1;
        sprite.material = rf::core::MaterialHandle{index, 1};
        sprite.entity_index = index + 2;
        sprite.entity_generation = index == 0 ? 0u : 1u;
        return sprite;
    }

    template <std::size_t N>
    struct Columns
    {
        rf::core::SpritePosition positions[N]{};
        rf::core::SpriteSize sizes[N]{};
        rf::core::SpriteRotation rotations[N]{};
        rf::core::SpriteUv uvs[N]{};
        rf::core::SpriteColor colors[N]{};
        rf::core::SpriteBatchKey keys[N]{};

        void bind(rf::core::RenderScene& scene, std::uint32_t capacity)
        {
            scene.positions = positions;
            scene.sizes = sizes;
            scene.rotations = rotations;
            scene.uvs = uvs;
            scene.colors = colors;
            scene.batch_keys = keys;
            scene.sprite_capacity = capacity;
        }
    };

    void expect_filled(const rf::core::RenderScene& scene,
                       std::uint32_t index,
                       const rf::core::SpriteInstance& expected)
    {
        EXPECT_EQ(scene.positions[index].x, expected.x);
        EXPECT_EQ(scene.positions[index].y, expected.y);
        EXPECT_EQ(std::bit_cast<std::uint32_t>(scene.rotations[index].angle),
                  std::bit_cast<std::uint32_t>(expected.rotation));
        rf::core::SpriteRotation rotation{};
        rf::core::store_sprite_rotation(expected.rotation, rotation);
        EXPECT_EQ(std::bit_cast<std::uint32_t>(scene.rotations[index].cos_angle),
                  std::bit_cast<std::uint32_t>(rotation.cos_angle));
        EXPECT_EQ(std::bit_cast<std::uint32_t>(scene.rotations[index].sin_angle),
                  std::bit_cast<std::uint32_t>(rotation.sin_angle));
        EXPECT_EQ(scene.sizes[index].scale_x, expected.scale_x);
        EXPECT_EQ(scene.sizes[index].scale_y, expected.scale_y);
        EXPECT_EQ(scene.sizes[index].width, expected.width);
        EXPECT_EQ(scene.sizes[index].height, expected.height);
        EXPECT_EQ(scene.uvs[index].u0, expected.uv_rect[0]);
        EXPECT_EQ(scene.uvs[index].v0, expected.uv_rect[1]);
        EXPECT_EQ(scene.uvs[index].u1, expected.uv_rect[2]);
        EXPECT_EQ(scene.uvs[index].v1, expected.uv_rect[3]);
        EXPECT_EQ(scene.colors[index].r, expected.color[0]);
        EXPECT_EQ(scene.colors[index].g, expected.color[1]);
        EXPECT_EQ(scene.colors[index].b, expected.color[2]);
        EXPECT_EQ(scene.colors[index].a, expected.color[3]);
        EXPECT_EQ(scene.batch_keys[index].layer, expected.layer);
        EXPECT_EQ(scene.batch_keys[index].material_index, expected.material.index);
        EXPECT_EQ(scene.batch_keys[index].material_generation, expected.material.generation);
        EXPECT_EQ(scene.batch_keys[index].entity_index, expected.entity_index);
        EXPECT_EQ(scene.batch_keys[index].entity_generation, expected.entity_generation);
    }
} // namespace

TEST(HeapProbe, operator_new_is_counted)
{
    const std::uint32_t before = g_heap_allocations;
    void* const probe = ::operator new(sizeof(int));
    ::operator delete(probe);
    const std::uint32_t after = g_heap_allocations;

    EXPECT_GT(after, before);
}

TEST(EBlendMode, enumerators_match_the_contract)
{
    EXPECT_EQ(static_cast<std::uint8_t>(rf::core::EBlendMode::Opaque), 1);
    EXPECT_EQ(static_cast<std::uint8_t>(rf::core::EBlendMode::Alpha), 2);
    EXPECT_EQ(static_cast<std::uint8_t>(rf::core::EBlendMode::Premultiplied), 3);
    EXPECT_NE(rf::core::EBlendMode::Opaque, rf::core::EBlendMode::Alpha);
    EXPECT_NE(rf::core::EBlendMode::Alpha, rf::core::EBlendMode::Premultiplied);
}

TEST(MaterialDesc, default_is_empty_opaque)
{
    constexpr rf::core::MaterialDesc desc{};

    EXPECT_EQ(desc.albedo, rf::core::TextureHandle{});
    EXPECT_EQ(desc.normal, rf::core::TextureHandle{});
    EXPECT_EQ(desc.blend, rf::core::EBlendMode::Opaque);
    EXPECT_EQ(desc.alpha_cutoff, 0.0f);
}

TEST(SpriteInstance, default_is_zero)
{
    constexpr rf::core::SpriteInstance sprite{};

    EXPECT_EQ(sprite.x, 0.0f);
    EXPECT_EQ(sprite.y, 0.0f);
    EXPECT_EQ(sprite.rotation, 0.0f);
    EXPECT_EQ(sprite.scale_x, 0.0f);
    EXPECT_EQ(sprite.scale_y, 0.0f);
    EXPECT_EQ(sprite.width, 0.0f);
    EXPECT_EQ(sprite.height, 0.0f);
    EXPECT_EQ(sprite.layer, 0u);
    EXPECT_EQ(sprite.material, rf::core::MaterialHandle{});
    EXPECT_EQ(sprite.entity_index, 0u);
    EXPECT_EQ(sprite.entity_generation, 0u);

    for (std::uint32_t i = 0; i < 4; ++i)
    {
        EXPECT_EQ(sprite.uv_rect[i], 0.0f);
        EXPECT_EQ(sprite.color[i], 0.0f);
    }
}

TEST(RenderScene, default_is_empty_storage)
{
    constexpr rf::core::RenderScene scene{};

    EXPECT_EQ(scene.positions, nullptr);
    EXPECT_EQ(scene.sizes, nullptr);
    EXPECT_EQ(scene.rotations, nullptr);
    EXPECT_EQ(scene.uvs, nullptr);
    EXPECT_EQ(scene.colors, nullptr);
    EXPECT_EQ(scene.batch_keys, nullptr);
    EXPECT_EQ(scene.sprite_count, 0u);
    EXPECT_EQ(scene.sprite_capacity, 0u);
    EXPECT_EQ(scene.materials, nullptr);
    EXPECT_EQ(scene.material_count, 0u);
    EXPECT_EQ(scene.material_capacity, 0u);
}

TEST(FillMaterials, default_desc_is_invalid_argument)
{
    rf::core::MaterialDesc storage{};
    rf::core::MaterialHandle handle{4, 5};
    rf::core::RenderScene scene{};
    scene.materials = &storage;
    scene.material_capacity = 1;
    const rf::core::MaterialDesc desc{};

    EXPECT_EQ(rf::core::fill_materials(scene, &desc, 1, &handle),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(scene.material_count, 0u);
    EXPECT_EQ(handle, (rf::core::MaterialHandle{4, 5}));
    expect_same_material(storage, rf::core::MaterialDesc{});
}

TEST(FillMaterials, empty_normal_is_invalid_argument)
{
    rf::core::MaterialDesc storage{};
    rf::core::MaterialHandle handle{4, 5};
    rf::core::RenderScene scene{};
    scene.materials = &storage;
    scene.material_count = 0;
    scene.material_capacity = 4;

    rf::core::MaterialDesc missing_index{};
    missing_index.normal = rf::core::TextureHandle{7, 0};
    missing_index.albedo = rf::core::TextureHandle{1, 1};

    EXPECT_EQ(rf::core::fill_materials(scene, &missing_index, 1, &handle),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(scene.material_count, 0u);
    EXPECT_EQ(handle, (rf::core::MaterialHandle{4, 5}));
    EXPECT_EQ(storage.normal, rf::core::TextureHandle{});
}

TEST(FillMaterials, empty_normal_wins_over_empty_capacity)
{
    const rf::core::MaterialDesc desc{};
    rf::core::RenderScene scene{};

    EXPECT_EQ(rf::core::fill_materials(scene, &desc, 1, nullptr),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(scene.material_count, 0u);
    EXPECT_EQ(scene.material_capacity, 0u);
}

TEST(FillMaterials, capacity_zero_rejects_one)
{
    const rf::core::MaterialDesc desc = material_with(0, rf::core::EBlendMode::Opaque, 0.0f, 0);
    rf::core::MaterialHandle handle{4, 5};
    rf::core::RenderScene scene{};

    EXPECT_EQ(rf::core::fill_materials(scene, &desc, 1, &handle), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(scene.material_count, 0u);
    EXPECT_EQ(handle, (rf::core::MaterialHandle{4, 5}));
    EXPECT_EQ(scene.materials, nullptr);
}

TEST(FillMaterials, null_arguments_are_invalid)
{
    rf::core::MaterialDesc storage = material_with(3, rf::core::EBlendMode::Alpha, 0.5f, 2);
    rf::core::MaterialHandle handle{4, 5};
    const rf::core::MaterialDesc source = material_with(1, rf::core::EBlendMode::Opaque, 0.0f, 0);
    rf::core::RenderScene scene{};
    scene.materials = &storage;
    scene.material_count = 2;
    scene.material_capacity = 4;

    EXPECT_EQ(rf::core::fill_materials(scene, nullptr, 1, &handle),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(scene.material_count, 2u);
    EXPECT_EQ(handle, (rf::core::MaterialHandle{4, 5}));
    expect_same_material(storage, material_with(3, rf::core::EBlendMode::Alpha, 0.5f, 2));

    scene.materials = nullptr;

    EXPECT_EQ(rf::core::fill_materials(scene, &source, 1, &handle),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(scene.material_count, 2u);
    EXPECT_EQ(handle, (rf::core::MaterialHandle{4, 5}));

    scene.materials = &storage;

    EXPECT_EQ(rf::core::fill_materials(scene, &source, 1, nullptr),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(scene.material_count, 2u);
    expect_same_material(storage, material_with(3, rf::core::EBlendMode::Alpha, 0.5f, 2));

    rf::core::RenderScene empty{};

    EXPECT_EQ(rf::core::fill_materials(empty, nullptr, 1, nullptr),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(empty.material_count, 0u);
}

TEST(FillMaterials, one_and_many_fill_caller_storage)
{
    constexpr std::uint32_t many = 8;
    std::array<rf::core::MaterialDesc, many> storage{};
    std::array<rf::core::MaterialHandle, many> handles{};
    handles.fill(rf::core::MaterialHandle{9, 9});

    rf::core::RenderScene scene{};
    scene.materials = storage.data();
    scene.material_capacity = many;

    const rf::core::MaterialDesc one = material_with(0, rf::core::EBlendMode::Alpha, 0.25f, 0);
    const std::uint32_t before_one = g_heap_allocations;
    const rf::core::EStatus one_status = rf::core::fill_materials(scene, &one, 1, handles.data());
    const std::uint32_t after_one = g_heap_allocations;

    EXPECT_EQ(one_status, rf::core::EStatus::Ok);
    EXPECT_EQ(after_one, before_one);
    EXPECT_EQ(scene.material_count, 1u);
    EXPECT_EQ(scene.materials, storage.data());
    EXPECT_EQ(scene.material_capacity, many);
    expect_same_material(storage[0], one);
    EXPECT_EQ(handles[0], (rf::core::MaterialHandle{0, 1}));
    EXPECT_FALSE(handles[0] == rf::core::MaterialHandle{});
    EXPECT_FALSE((handles[0] == rf::core::MaterialHandle{0, 0}));
    EXPECT_EQ(handles[1], (rf::core::MaterialHandle{9, 9}));

    std::array<rf::core::MaterialDesc, many> source{};
    const rf::core::EBlendMode blends[] = {
        rf::core::EBlendMode::Opaque,
        rf::core::EBlendMode::Alpha,
        rf::core::EBlendMode::Premultiplied,
    };

    for (std::uint32_t i = 0; i < many; ++i)
    {
        source[i] =
            material_with(i, blends[i % 3], static_cast<float>(i) * 0.1f, i == 0 ? 0u : i + 1);
    }

    const std::uint32_t before_many = g_heap_allocations;
    const rf::core::EStatus many_status =
        rf::core::fill_materials(scene, source.data(), many, handles.data());
    const std::uint32_t after_many = g_heap_allocations;

    EXPECT_EQ(many_status, rf::core::EStatus::Ok);
    EXPECT_EQ(after_many, before_many);
    EXPECT_EQ(scene.material_count, many);
    EXPECT_EQ(scene.materials, storage.data());

    for (std::uint32_t i = 0; i < many; ++i)
    {
        expect_same_material(storage[i], source[i]);
        EXPECT_EQ(handles[i], (rf::core::MaterialHandle{i, 1}));
        EXPECT_NE(handles[i].generation, 0u);
        EXPECT_FALSE((handles[i] == rf::core::MaterialHandle{i, 0}));

        if (i + 1 < many)
        {
            EXPECT_LT(handles[i], handles[i + 1]);
        }
    }
}

TEST(FillMaterials, full_capacity_leaves_storage_unchanged)
{
    constexpr std::uint32_t capacity = 2;
    std::array<rf::core::MaterialDesc, capacity> storage{};
    std::array<rf::core::MaterialHandle, 4> handles{};
    handles.fill(rf::core::MaterialHandle{8, 8});

    std::array<rf::core::MaterialDesc, capacity> first{};
    first[0] = material_with(1, rf::core::EBlendMode::Opaque, 0.0f, 0);
    first[1] = material_with(2, rf::core::EBlendMode::Premultiplied, 1.0f, 4);

    rf::core::RenderScene scene{};
    scene.materials = storage.data();
    scene.material_capacity = capacity;

    ASSERT_EQ(rf::core::fill_materials(scene, first.data(), capacity, handles.data()),
              rf::core::EStatus::Ok);
    EXPECT_EQ(scene.material_count, capacity);

    std::array<rf::core::MaterialDesc, 3> overflow{};

    for (std::uint32_t i = 0; i < 3; ++i)
    {
        overflow[i] = material_with(10 + i, rf::core::EBlendMode::Alpha, 0.2f, 6);
    }

    EXPECT_EQ(rf::core::fill_materials(scene, overflow.data(), 3, handles.data()),
              rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(scene.material_count, capacity);
    EXPECT_EQ(scene.material_capacity, capacity);
    EXPECT_EQ(scene.materials, storage.data());
    expect_same_material(storage[0], first[0]);
    expect_same_material(storage[1], first[1]);
    EXPECT_EQ(handles[0], (rf::core::MaterialHandle{0, 1}));
    EXPECT_EQ(handles[1], (rf::core::MaterialHandle{1, 1}));
    EXPECT_EQ(handles[2], (rf::core::MaterialHandle{8, 8}));
}

TEST(FillMaterials, count_zero_clears_count_without_writing)
{
    rf::core::MaterialDesc storage = material_with(3, rf::core::EBlendMode::Alpha, 0.5f, 2);
    rf::core::MaterialHandle handle{4, 5};
    rf::core::RenderScene scene{};
    scene.materials = &storage;
    scene.material_count = 1;
    scene.material_capacity = 1;

    const std::uint32_t before = g_heap_allocations;

    EXPECT_EQ(rf::core::fill_materials(scene, nullptr, 0, nullptr), rf::core::EStatus::Ok);

    const std::uint32_t after = g_heap_allocations;

    EXPECT_EQ(after, before);
    EXPECT_EQ(scene.material_count, 0u);
    EXPECT_EQ(handle, (rf::core::MaterialHandle{4, 5}));
    expect_same_material(storage, material_with(3, rf::core::EBlendMode::Alpha, 0.5f, 2));

    rf::core::RenderScene empty{};

    EXPECT_EQ(rf::core::fill_materials(empty, nullptr, 0, nullptr), rf::core::EStatus::Ok);
    EXPECT_EQ(empty.material_count, 0u);
    EXPECT_EQ(empty.materials, nullptr);
}

TEST(FillMaterials, batch_with_one_empty_normal_writes_nothing)
{
    constexpr std::uint32_t capacity = 4;
    std::array<rf::core::MaterialDesc, capacity> storage{};
    std::array<rf::core::MaterialHandle, capacity> handles{};
    handles.fill(rf::core::MaterialHandle{8, 8});

    std::array<rf::core::MaterialDesc, 2> first{};
    first[0] = material_with(1, rf::core::EBlendMode::Opaque, 0.0f, 0);
    first[1] = material_with(2, rf::core::EBlendMode::Alpha, 0.5f, 3);

    rf::core::RenderScene scene{};
    scene.materials = storage.data();
    scene.material_capacity = capacity;

    ASSERT_EQ(rf::core::fill_materials(scene, first.data(), 2, handles.data()),
              rf::core::EStatus::Ok);

    std::array<rf::core::MaterialDesc, 3> mixed{};
    mixed[0] = material_with(4, rf::core::EBlendMode::Opaque, 0.0f, 1);
    mixed[1] = rf::core::MaterialDesc{};
    mixed[1].albedo = rf::core::TextureHandle{2, 1};
    mixed[2] = material_with(5, rf::core::EBlendMode::Premultiplied, 0.75f, 6);

    EXPECT_EQ(rf::core::fill_materials(scene, mixed.data(), 3, handles.data()),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(scene.material_count, 2u);
    expect_same_material(storage[0], first[0]);
    expect_same_material(storage[1], first[1]);
    expect_same_material(storage[2], rf::core::MaterialDesc{});
    EXPECT_EQ(handles[0], (rf::core::MaterialHandle{0, 1}));
    EXPECT_EQ(handles[1], (rf::core::MaterialHandle{1, 1}));
    EXPECT_EQ(handles[2], (rf::core::MaterialHandle{8, 8}));
}

TEST(FillSprites, capacity_zero_rejects_the_first_sprite)
{
    const rf::core::SpriteInstance sprite = sprite_with_marker(0);
    rf::core::RenderScene scene{};

    EXPECT_EQ(rf::core::fill_sprites(scene, &sprite, 1), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(scene.sprite_count, 0u);
    EXPECT_EQ(scene.sprite_capacity, 0u);
    EXPECT_EQ(scene.positions, nullptr);

    EXPECT_EQ(rf::core::fill_sprites(scene, nullptr, 1), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(scene.sprite_count, 0u);
}

TEST(FillSprites, null_arguments_are_invalid)
{
    Columns<1> columns{};
    const rf::core::SpriteInstance source = sprite_with_marker(1);
    rf::core::RenderScene scene{};
    columns.bind(scene, 4);
    columns.positions[0].x = 3.0f;
    scene.sprite_count = 2;

    EXPECT_EQ(rf::core::fill_sprites(scene, nullptr, 1), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(scene.sprite_count, 2u);
    EXPECT_EQ(columns.positions[0].x, 3.0f);

    scene.positions = nullptr;

    EXPECT_EQ(rf::core::fill_sprites(scene, &source, 1), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(scene.sprite_count, 2u);
    EXPECT_EQ(scene.positions, nullptr);

    columns.bind(scene, 4);
    scene.sprite_count = 0;
    scene.sizes = nullptr;

    EXPECT_EQ(rf::core::fill_sprites(scene, &source, 1), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(scene.sprite_count, 0u);
}

TEST(FillSprites, one_and_many_fill_caller_storage)
{
    constexpr std::uint32_t many = 8;
    Columns<many> columns{};
    rf::core::RenderScene scene{};
    columns.bind(scene, many);
    scene.sprite_count = 5;

    rf::core::SpriteInstance one{};
    one.x = -0.0f;
    one.y = 1.5f;
    one.rotation = -0.25f;
    one.scale_x = 2.0f;
    one.scale_y = -3.0f;
    one.width = 4.0f;
    one.height = 5.0f;
    one.uv_rect[0] = 0.0f;
    one.uv_rect[1] = 0.25f;
    one.uv_rect[2] = 0.5f;
    one.uv_rect[3] = 1.0f;
    one.color[0] = 0.2f;
    one.color[1] = 0.4f;
    one.color[2] = 0.6f;
    one.color[3] = 0.8f;
    one.layer = 9;
    one.material = rf::core::MaterialHandle{3, 1};
    one.entity_index = 4;
    one.entity_generation = 0;

    const std::uint32_t before_one = g_heap_allocations;
    const rf::core::EStatus one_status = rf::core::fill_sprites(scene, &one, 1);
    const std::uint32_t after_one = g_heap_allocations;

    EXPECT_EQ(one_status, rf::core::EStatus::Ok);
    EXPECT_EQ(after_one, before_one);
    EXPECT_EQ(scene.sprite_count, 1u);
    EXPECT_EQ(scene.sprite_capacity, many);
    EXPECT_EQ(scene.positions, columns.positions);
    EXPECT_EQ(scene.material_count, 0u);
    EXPECT_EQ(scene.materials, nullptr);
    expect_filled(scene, 0, one);
    EXPECT_TRUE(std::signbit(scene.positions[0].x));
    EXPECT_EQ(scene.batch_keys[1].layer, 0u);

    std::array<rf::core::SpriteInstance, many> source{};

    for (std::uint32_t i = 0; i < many; ++i)
    {
        source[i] = sprite_with_marker(i);
    }

    const std::uint32_t before_many = g_heap_allocations;
    const rf::core::EStatus many_status = rf::core::fill_sprites(scene, source.data(), many);
    const std::uint32_t after_many = g_heap_allocations;

    EXPECT_EQ(many_status, rf::core::EStatus::Ok);
    EXPECT_EQ(after_many, before_many);
    EXPECT_EQ(scene.sprite_count, many);
    EXPECT_EQ(scene.positions, columns.positions);

    for (std::uint32_t i = 0; i < many; ++i)
    {
        expect_filled(scene, i, source[i]);
    }
}

TEST(FillSprites, keeps_negative_zero_and_non_finite)
{
    Columns<1> columns{};
    rf::core::SpriteInstance source{};
    source.x = -0.0f;
    source.y = std::numeric_limits<float>::quiet_NaN();
    source.rotation = std::numeric_limits<float>::infinity();

    rf::core::RenderScene scene{};
    columns.bind(scene, 1);

    EXPECT_EQ(rf::core::fill_sprites(scene, &source, 1), rf::core::EStatus::Ok);
    EXPECT_EQ(scene.sprite_count, 1u);
    EXPECT_TRUE(std::signbit(scene.positions[0].x));
    EXPECT_TRUE(std::isnan(scene.positions[0].y));
    EXPECT_TRUE(std::isinf(scene.rotations[0].angle));
    EXPECT_TRUE(std::isnan(scene.rotations[0].cos_angle));
    EXPECT_TRUE(std::isnan(scene.rotations[0].sin_angle));
}

TEST(FillSprites, full_capacity_leaves_storage_unchanged)
{
    constexpr std::uint32_t capacity = 2;
    Columns<capacity> columns{};
    std::array<rf::core::SpriteInstance, capacity> first{};
    first[0] = sprite_with_marker(1);
    first[1] = sprite_with_marker(2);

    rf::core::RenderScene scene{};
    columns.bind(scene, capacity);

    ASSERT_EQ(rf::core::fill_sprites(scene, first.data(), capacity), rf::core::EStatus::Ok);

    std::array<rf::core::SpriteInstance, 3> overflow{};

    for (std::uint32_t i = 0; i < 3; ++i)
    {
        overflow[i] = sprite_with_marker(10 + i);
    }

    EXPECT_EQ(rf::core::fill_sprites(scene, overflow.data(), 3), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(scene.sprite_count, capacity);
    EXPECT_EQ(scene.sprite_capacity, capacity);
    EXPECT_EQ(scene.positions, columns.positions);
    expect_filled(scene, 0, first[0]);
    expect_filled(scene, 1, first[1]);
}

TEST(FillSprites, count_zero_clears_count_without_writing)
{
    Columns<1> columns{};
    rf::core::RenderScene scene{};
    columns.bind(scene, 1);
    scene.positions[0].x = 4.0f;
    scene.sprite_count = 1;

    const std::uint32_t before = g_heap_allocations;

    EXPECT_EQ(rf::core::fill_sprites(scene, nullptr, 0), rf::core::EStatus::Ok);

    const std::uint32_t after = g_heap_allocations;

    EXPECT_EQ(after, before);
    EXPECT_EQ(scene.sprite_count, 0u);
    EXPECT_EQ(scene.positions[0].x, 4.0f);

    rf::core::RenderScene empty{};

    EXPECT_EQ(rf::core::fill_sprites(empty, nullptr, 0), rf::core::EStatus::Ok);
    EXPECT_EQ(empty.sprite_count, 0u);
    EXPECT_EQ(empty.positions, nullptr);
}

TEST(FillSprites, second_fill_matches_the_first)
{
    constexpr std::uint32_t count = 4;
    std::array<rf::core::SpriteInstance, count> source{};

    for (std::uint32_t i = 0; i < count; ++i)
    {
        source[i] = sprite_with_marker(i);
        source[i].x = i == 0 ? -0.0f : source[i].x;
    }

    Columns<count> first_columns{};
    Columns<count> second_columns{};
    rf::core::RenderScene first{};
    rf::core::RenderScene second{};
    first_columns.bind(first, count);
    second_columns.bind(second, count);

    ASSERT_EQ(rf::core::fill_sprites(first, source.data(), count), rf::core::EStatus::Ok);
    ASSERT_EQ(rf::core::fill_sprites(second, source.data(), count), rf::core::EStatus::Ok);
    ASSERT_EQ(rf::core::fill_sprites(first, source.data(), count), rf::core::EStatus::Ok);

    EXPECT_EQ(first.sprite_count, count);
    EXPECT_EQ(second.sprite_count, count);
    EXPECT_EQ(std::memcmp(first.positions, second.positions, sizeof(first_columns.positions)), 0);
    EXPECT_EQ(std::memcmp(first.rotations, second.rotations, sizeof(first_columns.rotations)), 0);
    EXPECT_EQ(std::memcmp(first.batch_keys, second.batch_keys, sizeof(first_columns.keys)), 0);

    for (std::uint32_t i = 0; i < count; ++i)
    {
        expect_filled(first, i, source[i]);
    }

    EXPECT_TRUE(std::signbit(first.positions[0].x));
    EXPECT_TRUE(std::signbit(second.positions[0].x));
}

TEST(FillSprites, starts_at_index_zero)
{
    Columns<4> columns{};
    rf::core::RenderScene scene{};
    columns.bind(scene, 4);
    columns.positions[1].x = 2.5f;
    scene.sprite_count = 2;

    const rf::core::SpriteInstance replacement = sprite_with_marker(9);

    ASSERT_EQ(rf::core::fill_sprites(scene, &replacement, 1), rf::core::EStatus::Ok);
    EXPECT_EQ(scene.sprite_count, 1u);
    expect_filled(scene, 0, replacement);
    EXPECT_EQ(scene.positions[1].x, 2.5f);
}
