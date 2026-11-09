#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <rf/rf.hpp>
#include <type_traits>
#include <vector>

static_assert(std::is_trivially_copyable_v<rf::core::ECommandType>);
static_assert(std::is_trivially_copyable_v<rf::core::DrawSpritesCommand>);
static_assert(std::is_trivially_destructible_v<rf::core::DrawSpritesCommand>);
static_assert(std::is_trivially_copyable_v<rf::core::BuildStats>);
static_assert(std::is_trivially_destructible_v<rf::core::BuildStats>);
static_assert(std::is_trivially_copyable_v<rf::core::GpuSpriteInstance>);
static_assert(std::is_trivially_destructible_v<rf::core::GpuSpriteInstance>);
static_assert(std::is_trivially_copyable_v<rf::core::CommandStream>);
static_assert(std::is_trivially_destructible_v<rf::core::CommandStream>);
static_assert(std::is_trivially_copyable_v<rf::core::BuildDesc>);
static_assert(std::is_trivially_destructible_v<rf::core::BuildDesc>);
static_assert(std::is_member_function_pointer_v<decltype(&rf::core::CommandStream::command_hash)>);
static_assert(static_cast<std::uint8_t>(rf::core::ECommandType::Clear) == 1);
static_assert(static_cast<std::uint8_t>(rf::core::ECommandType::SetCamera) == 2);
static_assert(static_cast<std::uint8_t>(rf::core::ECommandType::DrawSprites) == 3);
static_assert(sizeof(rf::core::GpuSpriteInstance) == 80);
static_assert(sizeof(rf::core::GpuSpriteInstance) % 16 == 0);

namespace
{
    constexpr std::uint64_t k_fnv_offset = 14695981039346656037ull;
    constexpr std::uint64_t k_fnv_prime = 1099511628211ull;

    struct Oracle
    {
        std::uint64_t hash = k_fnv_offset;

        void u8(std::uint8_t byte)
        {
            hash ^= static_cast<std::uint64_t>(byte);
            hash *= k_fnv_prime;
        }

        void u32(std::uint32_t value)
        {
            u8(static_cast<std::uint8_t>(value));
            u8(static_cast<std::uint8_t>(value >> 8));
            u8(static_cast<std::uint8_t>(value >> 16));
            u8(static_cast<std::uint8_t>(value >> 24));
        }

        void u64(std::uint64_t value)
        {
            u32(static_cast<std::uint32_t>(value));
            u32(static_cast<std::uint32_t>(value >> 32));
        }

        void f32(float value)
        {
            if (value == 0.0f)
            {
                value = 0.0f;
            }

            u32(std::bit_cast<std::uint32_t>(value));
        }
    };

    std::uint32_t bits(float value)
    {
        return std::bit_cast<std::uint32_t>(value);
    }

    float canonical(float value)
    {
        if (value == 0.0f)
        {
            return 0.0f;
        }

        return value;
    }

    rf::core::Camera empty_camera()
    {
        rf::core::Camera camera{};
        camera.half_extent_y = 1.0f;
        camera.aspect = 1.0f;
        camera.viewport_width = 1;
        camera.viewport_height = 1;
        return camera;
    }

    rf::core::MaterialDesc material(rf::core::EBlendMode blend)
    {
        rf::core::MaterialDesc desc{};
        desc.normal = rf::core::TextureHandle{0, 1};
        desc.blend = blend;
        return desc;
    }

    rf::core::SpriteInstance sprite_at(std::uint32_t material_index,
                                       std::uint32_t entity_index,
                                       float x)
    {
        rf::core::SpriteInstance sprite{};
        sprite.x = x;
        sprite.y = -2.0f;
        sprite.scale_x = 2.0f;
        sprite.scale_y = 3.0f;
        sprite.width = 4.0f;
        sprite.height = 5.0f;
        sprite.uv_rect[2] = 1.0f;
        sprite.uv_rect[3] = 0.5f;
        sprite.color[0] = 0.25f;
        sprite.color[1] = 0.5f;
        sprite.color[2] = 0.75f;
        sprite.color[3] = 1.0f;
        sprite.material = rf::core::MaterialHandle{material_index, 1};
        sprite.entity_index = entity_index;
        sprite.entity_generation = 1;
        return sprite;
    }

    struct SceneBuf
    {
        rf::core::RenderScene scene{};
        std::vector<rf::core::MaterialDesc> materials;
        std::vector<rf::core::SpriteInstance> sprites;
        std::vector<rf::core::SpritePosition> positions;
        std::vector<rf::core::SpriteSize> sizes;
        std::vector<rf::core::SpriteRotation> rotations;
        std::vector<rf::core::SpriteUv> uvs;
        std::vector<rf::core::SpriteColor> colors;
        std::vector<rf::core::SpriteBatchKey> batch_keys;

        void bind()
        {
            const auto count = static_cast<std::uint32_t>(sprites.size());
            positions.resize(count);
            sizes.resize(count);
            rotations.resize(count);
            uvs.resize(count);
            colors.resize(count);
            batch_keys.resize(count);
            scene.materials = materials.empty() ? nullptr : materials.data();
            scene.material_count = static_cast<std::uint32_t>(materials.size());
            scene.material_capacity = scene.material_count;
            scene.positions = count == 0 ? nullptr : positions.data();
            scene.sizes = count == 0 ? nullptr : sizes.data();
            scene.rotations = count == 0 ? nullptr : rotations.data();
            scene.uvs = count == 0 ? nullptr : uvs.data();
            scene.colors = count == 0 ? nullptr : colors.data();
            scene.batch_keys = count == 0 ? nullptr : batch_keys.data();
            scene.sprite_capacity = count;
            scene.sprite_count = 0;

            if (count > 0)
            {
                const rf::core::EStatus status =
                    rf::core::fill_sprites(scene, sprites.data(), count);
                EXPECT_EQ(status, rf::core::EStatus::Ok);
            }
        }
    };

    struct StreamBuf
    {
        std::vector<rf::core::DrawSpritesCommand> draws;
        std::vector<rf::core::GpuSpriteInstance> instances;
        rf::core::CommandStream stream{};

        explicit StreamBuf(std::uint32_t draw_capacity, std::uint32_t instance_capacity)
        {
            draws.resize(draw_capacity);
            instances.resize(instance_capacity);
            stream.draws = draw_capacity == 0 ? nullptr : draws.data();
            stream.draw_capacity = draw_capacity;
            stream.instances = instance_capacity == 0 ? nullptr : instances.data();
            stream.instance_capacity = instance_capacity;
        }
    };

    void mark(rf::core::CommandStream& stream)
    {
        stream.clear_r = 3.0f;
        stream.clear_g = 4.0f;
        stream.clear_b = 5.0f;
        stream.clear_a = 6.0f;

        for (float& value : stream.camera.clip)
        {
            value = 9.0f;
        }

        stream.draw_count = 21;
        stream.instance_count = 22;
        stream.stats.sprite_count = 23;
        stream.stats.batch_count = 24;
        stream.stats.clipped_lights = 25;
        stream.stats.ranges_used = 26;
    }

    void expect_unchanged(const rf::core::CommandStream& before,
                          const rf::core::CommandStream& after)
    {
        EXPECT_EQ(std::memcmp(&before, &after, sizeof(before)), 0);
    }

    void expect_canonical_clip(const rf::core::CameraMatrices& got, const rf::core::Camera& camera)
    {
        rf::core::CameraMatrices raw{};
        ASSERT_EQ(rf::core::camera_matrices(camera, raw), rf::core::EStatus::Ok);

        for (std::uint32_t i = 0; i < 16; ++i)
        {
            EXPECT_EQ(bits(got.clip[i]), bits(canonical(raw.clip[i]))) << i;
        }
    }

    std::uint64_t empty_scene_hash()
    {
        Oracle oracle;
        oracle.u32(0);
        oracle.u32(0);
        oracle.u32(0);
        oracle.u32(2);
        oracle.u8(static_cast<std::uint8_t>(rf::core::ECommandType::Clear));
        oracle.f32(0.0f);
        oracle.f32(0.0f);
        oracle.f32(0.0f);
        oracle.f32(0.0f);
        oracle.u8(static_cast<std::uint8_t>(rf::core::ECommandType::SetCamera));
        float clip[16] = {};
        clip[0] = 1.0f;
        clip[5] = 1.0f;
        clip[10] = -1.0f;
        clip[15] = 1.0f;

        for (const float value : clip)
        {
            oracle.f32(value);
        }

        oracle.u32(0);
        return oracle.hash;
    }

    void hash_instance(Oracle& oracle, const rf::core::GpuSpriteInstance& instance)
    {
        oracle.f32(instance.world_xx);
        oracle.f32(instance.world_xy);
        oracle.f32(instance.world_tx);
        oracle.f32(instance.world_yx);
        oracle.f32(instance.world_yy);
        oracle.f32(instance.world_ty);
        oracle.f32(instance.u0);
        oracle.f32(instance.v0);
        oracle.f32(instance.u1);
        oracle.f32(instance.v1);
        oracle.f32(instance.color_r);
        oracle.f32(instance.color_g);
        oracle.f32(instance.color_b);
        oracle.f32(instance.color_a);
        oracle.f32(instance.normal_scale);
        oracle.f32(instance.pad0);
        oracle.f32(instance.pad1);
        oracle.f32(instance.pad2);
        oracle.f32(instance.pad3);
        oracle.f32(instance.pad4);
    }

    rf::core::GpuSpriteInstance expected_instance(const rf::core::SpriteInstance& sprite)
    {
        rf::core::GpuSpriteInstance instance{};
        rf::core::SpriteRotation rotation{};
        rf::core::store_sprite_rotation(sprite.rotation, rotation);
        const float sine = rotation.sin_angle;
        const float cosine = rotation.cos_angle;
        instance.world_xx = canonical(sprite.scale_x * sprite.width * cosine);
        instance.world_xy = canonical(-sprite.scale_y * sprite.height * sine);
        instance.world_tx = canonical(sprite.x);
        instance.world_yx = canonical(sprite.scale_x * sprite.width * sine);
        instance.world_yy = canonical(sprite.scale_y * sprite.height * cosine);
        instance.world_ty = canonical(sprite.y);
        instance.u0 = canonical(sprite.uv_rect[0]);
        instance.v0 = canonical(sprite.uv_rect[1]);
        instance.u1 = canonical(sprite.uv_rect[2]);
        instance.v1 = canonical(sprite.uv_rect[3]);
        instance.color_r = canonical(sprite.color[0]);
        instance.color_g = canonical(sprite.color[1]);
        instance.color_b = canonical(sprite.color[2]);
        instance.color_a = canonical(sprite.color[3]);
        instance.normal_scale = 1.0f;
        return instance;
    }

    void expect_instance_bits(const rf::core::GpuSpriteInstance& got,
                              const rf::core::GpuSpriteInstance& expected)
    {
        EXPECT_EQ(bits(got.world_xx), bits(expected.world_xx));
        EXPECT_EQ(bits(got.world_xy), bits(expected.world_xy));
        EXPECT_EQ(bits(got.world_tx), bits(expected.world_tx));
        EXPECT_EQ(bits(got.world_yx), bits(expected.world_yx));
        EXPECT_EQ(bits(got.world_yy), bits(expected.world_yy));
        EXPECT_EQ(bits(got.world_ty), bits(expected.world_ty));
        EXPECT_EQ(bits(got.u0), bits(expected.u0));
        EXPECT_EQ(bits(got.v0), bits(expected.v0));
        EXPECT_EQ(bits(got.u1), bits(expected.u1));
        EXPECT_EQ(bits(got.v1), bits(expected.v1));
        EXPECT_EQ(bits(got.color_r), bits(expected.color_r));
        EXPECT_EQ(bits(got.color_g), bits(expected.color_g));
        EXPECT_EQ(bits(got.color_b), bits(expected.color_b));
        EXPECT_EQ(bits(got.color_a), bits(expected.color_a));
        EXPECT_EQ(bits(got.normal_scale), bits(1.0f));
        EXPECT_EQ(bits(got.pad0), 0u);
        EXPECT_EQ(bits(got.pad1), 0u);
        EXPECT_EQ(bits(got.pad2), 0u);
        EXPECT_EQ(bits(got.pad3), 0u);
        EXPECT_EQ(bits(got.pad4), 0u);
    }

    rf::core::EStatus build(const rf::core::RenderScene& scene, rf::core::CommandStream& stream)
    {
        return rf::core::build_commands(scene, rf::core::BuildDesc{1}, stream);
    }

    rf::core::EStatus build_at(const rf::core::RenderScene& scene,
                               std::uint32_t threads,
                               rf::core::CommandStream& stream)
    {
        return rf::core::build_commands(scene, rf::core::BuildDesc{threads}, stream);
    }

    void expect_same_commands(const rf::core::CommandStream& lhs,
                              const rf::core::CommandStream& rhs)
    {
        EXPECT_EQ(bits(lhs.clear_r), bits(rhs.clear_r));
        EXPECT_EQ(bits(lhs.clear_g), bits(rhs.clear_g));
        EXPECT_EQ(bits(lhs.clear_b), bits(rhs.clear_b));
        EXPECT_EQ(bits(lhs.clear_a), bits(rhs.clear_a));

        for (std::uint32_t index = 0; index < 16u; ++index)
        {
            EXPECT_EQ(bits(lhs.camera.clip[index]), bits(rhs.camera.clip[index])) << index;
        }

        ASSERT_EQ(lhs.draw_count, rhs.draw_count);
        ASSERT_EQ(lhs.instance_count, rhs.instance_count);
        EXPECT_EQ(lhs.stats.sprite_count, rhs.stats.sprite_count);
        EXPECT_EQ(lhs.stats.batch_count, rhs.stats.batch_count);
        EXPECT_EQ(lhs.stats.clipped_lights, rhs.stats.clipped_lights);

        for (std::uint32_t index = 0; index < lhs.draw_count; ++index)
        {
            EXPECT_EQ(lhs.draws[index].sort_key.value, rhs.draws[index].sort_key.value);
            EXPECT_EQ(lhs.draws[index].pipeline, rhs.draws[index].pipeline);
            EXPECT_EQ(lhs.draws[index].material, rhs.draws[index].material);
            EXPECT_EQ(lhs.draws[index].first_instance, rhs.draws[index].first_instance);
            EXPECT_EQ(lhs.draws[index].instance_count, rhs.draws[index].instance_count);
        }

        if (lhs.instance_count > 0u)
        {
            EXPECT_EQ(std::memcmp(lhs.instances,
                                  rhs.instances,
                                  sizeof(rf::core::GpuSpriteInstance) * lhs.instance_count),
                      0);
        }

        EXPECT_EQ(lhs.command_hash(), rhs.command_hash());
    }

    void expect_failure(rf::core::EStatus status,
                        const rf::core::RenderScene& scene,
                        StreamBuf& storage)
    {
        if (!storage.draws.empty())
        {
            storage.draws[0].instance_count = 42;
        }

        if (!storage.instances.empty())
        {
            storage.instances[0].world_tx = 42.0f;
        }

        mark(storage.stream);
        const rf::core::CommandStream before = storage.stream;
        EXPECT_EQ(build(scene, storage.stream), status);
        expect_unchanged(before, storage.stream);

        if (!storage.draws.empty())
        {
            EXPECT_EQ(storage.draws[0].instance_count, 42u);
        }

        if (!storage.instances.empty())
        {
            EXPECT_EQ(bits(storage.instances[0].world_tx), bits(42.0f));
        }
    }
} // namespace

TEST(CommandBuild, empty_scene_has_stable_hash_and_no_draws)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.bind();
    StreamBuf first(0, 0);
    mark(first.stream);
    StreamBuf second(4, 4);

    ASSERT_EQ(build(scene.scene, first.stream), rf::core::EStatus::Ok);
    ASSERT_EQ(build(scene.scene, second.stream), rf::core::EStatus::Ok);

    EXPECT_EQ(first.stream.draw_count, 0u);
    EXPECT_EQ(first.stream.instance_count, 0u);
    EXPECT_EQ(first.stream.draw_capacity, 0u);
    EXPECT_EQ(first.stream.instance_capacity, 0u);
    EXPECT_EQ(first.stream.stats.sprite_count, 0u);
    EXPECT_EQ(first.stream.stats.batch_count, 0u);
    EXPECT_EQ(first.stream.stats.clipped_lights, 0u);
    EXPECT_EQ(first.stream.stats.ranges_used, 0u);
    EXPECT_EQ(bits(first.stream.clear_r), 0u);
    EXPECT_EQ(bits(first.stream.clear_g), 0u);
    EXPECT_EQ(bits(first.stream.clear_b), 0u);
    EXPECT_EQ(bits(first.stream.clear_a), 0u);
    EXPECT_EQ(bits(first.stream.camera.clip[12]), 0u);
    EXPECT_EQ(bits(first.stream.camera.clip[13]), 0u);
    expect_canonical_clip(first.stream.camera, scene.scene.camera);

    const std::uint64_t hash = first.stream.command_hash();
    EXPECT_EQ(hash, empty_scene_hash());
    EXPECT_EQ(hash, first.stream.command_hash());
    EXPECT_EQ(hash, second.stream.command_hash());
    EXPECT_EQ(second.stream.draw_count, 0u);
    EXPECT_EQ(second.stream.draw_capacity, 4u);
    EXPECT_EQ(second.stream.instance_capacity, 4u);
}

TEST(CommandBuild, default_scene_is_invalid_argument)
{
    const rf::core::RenderScene scene{};
    StreamBuf storage(1, 1);
    expect_failure(rf::core::EStatus::InvalidArgument, scene, storage);
}

TEST(CommandBuild, one_sprite_produces_one_draw)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.scene.camera.clear_r = 0.1f;
    scene.scene.camera.clear_g = 0.2f;
    scene.scene.camera.clear_b = 0.3f;
    scene.scene.camera.clear_a = 0.4f;
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.sprites.push_back(sprite_at(0, 7, 1.0f));
    scene.bind();
    StreamBuf storage(2, 2);
    StreamBuf again(2, 2);

    ASSERT_EQ(build(scene.scene, storage.stream), rf::core::EStatus::Ok);
    ASSERT_EQ(build(scene.scene, again.stream), rf::core::EStatus::Ok);

    EXPECT_EQ(storage.stream.draw_count, 1u);
    EXPECT_EQ(storage.stream.instance_count, 1u);
    EXPECT_EQ(storage.stream.draw_capacity, 2u);
    EXPECT_EQ(storage.stream.instance_capacity, 2u);
    EXPECT_EQ(storage.stream.stats.sprite_count, 1u);
    EXPECT_EQ(storage.stream.stats.batch_count, 1u);
    EXPECT_EQ(storage.stream.stats.clipped_lights, 0u);
    EXPECT_EQ(storage.stream.stats.ranges_used, 1u);
    EXPECT_EQ(bits(storage.stream.clear_r), bits(0.1f));
    EXPECT_EQ(bits(storage.stream.clear_g), bits(0.2f));
    EXPECT_EQ(bits(storage.stream.clear_b), bits(0.3f));
    EXPECT_EQ(bits(storage.stream.clear_a), bits(0.4f));
    expect_canonical_clip(storage.stream.camera, scene.scene.camera);

    const rf::core::DrawSpritesCommand& draw = storage.draws[0];
    EXPECT_EQ(draw.sort_key, rf::core::pack_sort_key(0, 0, 0, 0, 0));
    EXPECT_EQ(draw.pipeline.index, 0u);
    EXPECT_EQ(draw.pipeline.generation, 1u);
    EXPECT_EQ(draw.material.index, 0u);
    EXPECT_EQ(draw.material.generation, 1u);
    EXPECT_EQ(draw.first_instance, 0u);
    EXPECT_EQ(draw.instance_count, 1u);
    const rf::core::GpuSpriteInstance expected = expected_instance(scene.sprites[0]);
    expect_instance_bits(storage.instances[0], expected);
    EXPECT_EQ(bits(expected.world_xx), bits(8.0f));
    EXPECT_EQ(bits(expected.world_xy), 0u);
    EXPECT_EQ(bits(expected.world_tx), bits(1.0f));
    EXPECT_EQ(bits(expected.world_yx), 0u);
    EXPECT_EQ(bits(expected.world_yy), bits(15.0f));
    EXPECT_EQ(bits(expected.world_ty), bits(-2.0f));

    Oracle oracle;
    oracle.u32(1);
    oracle.u32(1);
    oracle.u32(0);
    oracle.u32(3);
    oracle.u8(static_cast<std::uint8_t>(rf::core::ECommandType::Clear));
    oracle.f32(0.1f);
    oracle.f32(0.2f);
    oracle.f32(0.3f);
    oracle.f32(0.4f);
    oracle.u8(static_cast<std::uint8_t>(rf::core::ECommandType::SetCamera));

    for (const float value : storage.stream.camera.clip)
    {
        oracle.f32(value);
    }

    oracle.u8(static_cast<std::uint8_t>(rf::core::ECommandType::DrawSprites));
    oracle.u64(draw.sort_key.value);
    oracle.u32(0);
    oracle.u32(1);
    oracle.u32(0);
    oracle.u32(1);
    oracle.u32(0);
    oracle.u32(1);
    oracle.u32(1);
    hash_instance(oracle, expected);
    EXPECT_EQ(storage.stream.command_hash(), oracle.hash);
    EXPECT_EQ(storage.stream.command_hash(), again.stream.command_hash());
    EXPECT_NE(storage.stream.command_hash(), empty_scene_hash());

    scene.sprites[0].rotation = 0.3f;
    scene.bind();
    ASSERT_EQ(build(scene.scene, storage.stream), rf::core::EStatus::Ok);
    expect_instance_bits(storage.instances[0], expected_instance(scene.sprites[0]));
}

TEST(CommandBuild, many_sprites_that_share_a_material_produce_one_draw)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.sprites.push_back(sprite_at(0, 5, 5.0f));
    scene.sprites.push_back(sprite_at(0, 1, 1.0f));
    scene.sprites.push_back(sprite_at(0, 4, 4.0f));
    scene.bind();
    StreamBuf storage(1, 3);

    ASSERT_EQ(build(scene.scene, storage.stream), rf::core::EStatus::Ok);

    EXPECT_EQ(storage.stream.draw_count, 1u);
    EXPECT_EQ(storage.stream.instance_count, 3u);
    EXPECT_EQ(storage.stream.stats.sprite_count, 3u);
    EXPECT_EQ(storage.stream.stats.batch_count, 1u);
    EXPECT_EQ(storage.stream.stats.ranges_used, 1u);
    EXPECT_EQ(storage.draws[0].material.index, 0u);
    EXPECT_EQ(storage.draws[0].first_instance, 0u);
    EXPECT_EQ(storage.draws[0].instance_count, 3u);
    EXPECT_EQ(bits(storage.instances[0].world_tx), bits(1.0f));
    EXPECT_EQ(bits(storage.instances[1].world_tx), bits(4.0f));
    EXPECT_EQ(bits(storage.instances[2].world_tx), bits(5.0f));
}

TEST(CommandBuild, two_materials_produce_two_draws_ordered_by_material_index)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.sprites.push_back(sprite_at(1, 3, 10.0f));
    scene.sprites.push_back(sprite_at(0, 9, 20.0f));
    scene.sprites.push_back(sprite_at(0, 4, 30.0f));
    scene.bind();
    StreamBuf storage(2, 3);

    ASSERT_EQ(build(scene.scene, storage.stream), rf::core::EStatus::Ok);

    EXPECT_EQ(storage.stream.draw_count, 2u);
    EXPECT_EQ(storage.stream.instance_count, 3u);
    EXPECT_EQ(storage.draws[0].material.index, 0u);
    EXPECT_EQ(storage.draws[0].first_instance, 0u);
    EXPECT_EQ(storage.draws[0].instance_count, 2u);
    EXPECT_EQ(storage.draws[1].material.index, 1u);
    EXPECT_EQ(storage.draws[1].first_instance, 2u);
    EXPECT_EQ(storage.draws[1].instance_count, 1u);
    EXPECT_EQ(bits(storage.instances[0].world_tx), bits(30.0f));
    EXPECT_EQ(bits(storage.instances[1].world_tx), bits(20.0f));
    EXPECT_EQ(bits(storage.instances[2].world_tx), bits(10.0f));

    std::uint8_t pass = 0;
    std::uint8_t layer = 0;
    std::uint16_t pipeline = 0;
    std::uint16_t material_index = 0;
    std::uint16_t sequence = 0;
    rf::core::unpack_sort_key(storage.draws[0].sort_key,
                              pass,
                              layer,
                              pipeline,
                              material_index,
                              sequence);
    EXPECT_EQ(sequence, 0u);
    rf::core::unpack_sort_key(storage.draws[1].sort_key,
                              pass,
                              layer,
                              pipeline,
                              material_index,
                              sequence);
    EXPECT_EQ(sequence, 1u);
    EXPECT_NE(storage.draws[0].sort_key.value & 0xffffu, storage.draws[1].sort_key.value & 0xffffu);
    EXPECT_LT(storage.draws[0].sort_key, storage.draws[1].sort_key);
}

TEST(CommandBuild, non_finite_sprite_float_is_invalid_argument)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.sprites.push_back(sprite_at(0, 1, 1.0f));
    scene.bind();
    StreamBuf storage(1, 1);
    const float bad[] = {
        std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(),
    };
    float* fields[] = {
        &scene.sprites[0].x,
        &scene.sprites[0].y,
        &scene.sprites[0].rotation,
        &scene.sprites[0].scale_x,
        &scene.sprites[0].scale_y,
        &scene.sprites[0].width,
        &scene.sprites[0].height,
        &scene.sprites[0].uv_rect[0],
        &scene.sprites[0].uv_rect[1],
        &scene.sprites[0].uv_rect[2],
        &scene.sprites[0].uv_rect[3],
        &scene.sprites[0].color[0],
        &scene.sprites[0].color[1],
        &scene.sprites[0].color[2],
        &scene.sprites[0].color[3],
    };

    for (float* field : fields)
    {
        const float saved = *field;

        for (const float value : bad)
        {
            *field = value;
            scene.bind();
            expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);
        }

        *field = saved;
    }
}

TEST(CommandBuild, negative_zero_and_positive_zero_hash_equal)
{
    SceneBuf positive;
    positive.scene.camera = empty_camera();
    positive.materials.push_back(material(rf::core::EBlendMode::Opaque));
    positive.sprites.push_back(sprite_at(0, 1, 0.0f));
    positive.sprites[0].color[0] = 0.0f;
    positive.scene.camera.clear_r = 0.0f;
    positive.bind();
    SceneBuf negative = positive;
    negative.sprites[0].x = -0.0f;
    negative.sprites[0].color[0] = -0.0f;
    negative.scene.camera.clear_r = -0.0f;
    negative.bind();
    StreamBuf positive_stream(1, 1);
    StreamBuf negative_stream(1, 1);

    ASSERT_EQ(build(positive.scene, positive_stream.stream), rf::core::EStatus::Ok);
    ASSERT_EQ(build(negative.scene, negative_stream.stream), rf::core::EStatus::Ok);

    EXPECT_EQ(bits(negative_stream.instances[0].world_tx), 0u);
    EXPECT_EQ(bits(negative_stream.instances[0].color_r), 0u);
    EXPECT_EQ(bits(negative_stream.stream.clear_r), 0u);
    EXPECT_EQ(positive_stream.stream.command_hash(), negative_stream.stream.command_hash());

    rf::core::GpuSpriteInstance negative_bits{};
    rf::core::GpuSpriteInstance positive_bits{};
    negative_bits.world_tx = -0.0f;
    rf::core::CommandStream hashed_negative{};
    rf::core::CommandStream hashed_positive{};
    hashed_negative.instances = &negative_bits;
    hashed_negative.instance_count = 1;
    hashed_negative.instance_capacity = 1;
    hashed_positive.instances = &positive_bits;
    hashed_positive.instance_count = 1;
    hashed_positive.instance_capacity = 1;
    EXPECT_EQ(hashed_negative.command_hash(), hashed_positive.command_hash());
    EXPECT_EQ(bits(-0.0f), 0x80000000u);
}

TEST(CommandBuild, stale_material_handle_is_stale_handle)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.sprites.push_back(sprite_at(0, 1, 1.0f));
    scene.sprites[0].material.generation = 0;
    scene.bind();
    StreamBuf storage(1, 1);
    expect_failure(rf::core::EStatus::StaleHandle, scene.scene, storage);

    scene.sprites[0].material = rf::core::MaterialHandle{1, 1};
    scene.bind();
    expect_failure(rf::core::EStatus::StaleHandle, scene.scene, storage);

    scene.sprites[0].material = rf::core::MaterialHandle{0, 2};
    scene.bind();
    expect_failure(rf::core::EStatus::StaleHandle, scene.scene, storage);

    scene.materials.clear();
    scene.sprites[0].material = rf::core::MaterialHandle{0, 1};
    scene.bind();
    expect_failure(rf::core::EStatus::StaleHandle, scene.scene, storage);
}

TEST(CommandBuild, filling_past_draw_capacity_is_out_of_capacity)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.sprites.push_back(sprite_at(0, 1, 1.0f));
    scene.bind();
    StreamBuf none(0, 1);
    expect_failure(rf::core::EStatus::OutOfCapacity, scene.scene, none);

    scene.sprites.push_back(sprite_at(1, 2, 2.0f));
    scene.bind();
    StreamBuf one_draw(1, 2);
    expect_failure(rf::core::EStatus::OutOfCapacity, scene.scene, one_draw);

    StreamBuf exact(2, 2);
    ASSERT_EQ(build(scene.scene, exact.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(exact.stream.draw_count, 2u);
    EXPECT_EQ(exact.stream.draw_capacity, 2u);
    EXPECT_EQ(exact.stream.instance_count, 2u);
    EXPECT_EQ(exact.stream.instance_capacity, 2u);
}

TEST(CommandBuild, instance_capacity_zero_one_and_many)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.sprites.push_back(sprite_at(0, 1, 1.0f));
    scene.sprites.push_back(sprite_at(0, 2, 2.0f));
    scene.sprites.push_back(sprite_at(0, 3, 3.0f));
    scene.bind();
    StreamBuf none(1, 0);
    expect_failure(rf::core::EStatus::OutOfCapacity, scene.scene, none);
    StreamBuf short_storage(1, 2);
    expect_failure(rf::core::EStatus::OutOfCapacity, scene.scene, short_storage);
    StreamBuf exact(1, 3);
    ASSERT_EQ(build(scene.scene, exact.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(exact.stream.draw_count, 1u);
    EXPECT_EQ(exact.stream.instance_count, 3u);
    EXPECT_EQ(exact.stream.instance_capacity, 3u);
}

TEST(CommandBuild, thread_count_zero_is_invalid_argument)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.sprites.push_back(sprite_at(0, 1, 1.0f));
    scene.sprites[0].material.generation = 0;
    scene.bind();
    StreamBuf storage(1, 1);
    mark(storage.stream);
    const rf::core::CommandStream before = storage.stream;

    EXPECT_EQ(rf::core::build_commands(scene.scene, rf::core::BuildDesc{0}, storage.stream),
              rf::core::EStatus::InvalidArgument);
    expect_unchanged(before, storage.stream);
    EXPECT_EQ(build_at(scene.scene, 2u, storage.stream), rf::core::EStatus::StaleHandle);
    expect_unchanged(before, storage.stream);
}

TEST(CommandBuild, second_build_replaces_counts_and_keeps_capacity)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.sprites.push_back(sprite_at(0, 1, 1.0f));
    scene.sprites.push_back(sprite_at(1, 2, 2.0f));
    scene.bind();
    StreamBuf storage(2, 2);
    ASSERT_EQ(build(scene.scene, storage.stream), rf::core::EStatus::Ok);
    const std::uint64_t two_draws = storage.stream.command_hash();

    scene.sprites.pop_back();
    scene.bind();
    StreamBuf fresh(2, 2);
    ASSERT_EQ(build(scene.scene, fresh.stream), rf::core::EStatus::Ok);
    ASSERT_EQ(build(scene.scene, storage.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.stream.draw_count, 1u);
    EXPECT_EQ(storage.stream.instance_count, 1u);
    EXPECT_EQ(storage.stream.draw_capacity, 2u);
    EXPECT_EQ(storage.stream.instance_capacity, 2u);
    EXPECT_EQ(storage.stream.command_hash(), fresh.stream.command_hash());
    EXPECT_NE(storage.stream.command_hash(), two_draws);

    scene.sprites.clear();
    scene.bind();
    ASSERT_EQ(build(scene.scene, storage.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.stream.draw_count, 0u);
    EXPECT_EQ(storage.stream.instance_count, 0u);
    EXPECT_EQ(storage.stream.stats.ranges_used, 0u);
    EXPECT_EQ(storage.stream.draw_capacity, 2u);
    EXPECT_EQ(storage.stream.command_hash(), empty_scene_hash());
}

TEST(CommandBuild, draws_order_by_pass_then_layer_then_pipeline)
{
    SceneBuf layers;
    layers.scene.camera = empty_camera();
    layers.materials.push_back(material(rf::core::EBlendMode::Opaque));
    layers.sprites.push_back(sprite_at(0, 1, 1.0f));
    layers.sprites.push_back(sprite_at(0, 2, 2.0f));
    layers.sprites[0].layer = 2;
    layers.sprites[1].layer = 0;
    layers.bind();
    StreamBuf layer_stream(2, 2);
    ASSERT_EQ(build(layers.scene, layer_stream.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(layer_stream.stream.draw_count, 2u);
    EXPECT_EQ(layer_stream.draws[0].sort_key, rf::core::pack_sort_key(0, 0, 0, 0, 0));
    EXPECT_EQ(layer_stream.draws[1].sort_key, rf::core::pack_sort_key(0, 2, 0, 0, 1));
    EXPECT_EQ(bits(layer_stream.instances[0].world_tx), bits(2.0f));
    EXPECT_EQ(bits(layer_stream.instances[1].world_tx), bits(1.0f));

    SceneBuf passes;
    passes.scene.camera = empty_camera();
    passes.materials.push_back(material(rf::core::EBlendMode::Alpha));
    passes.materials.push_back(material(rf::core::EBlendMode::Opaque));
    passes.sprites.push_back(sprite_at(0, 1, 1.0f));
    passes.sprites.push_back(sprite_at(1, 1, 2.0f));
    passes.bind();
    StreamBuf pass_stream(2, 2);
    ASSERT_EQ(build(passes.scene, pass_stream.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(pass_stream.draws[0].material.index, 1u);
    EXPECT_EQ(pass_stream.draws[0].pipeline.index, 0u);
    EXPECT_EQ(pass_stream.draws[1].material.index, 0u);
    EXPECT_EQ(pass_stream.draws[1].pipeline.index, 1u);
    EXPECT_EQ(pass_stream.draws[0].sort_key, rf::core::pack_sort_key(0, 0, 0, 1, 0));
    EXPECT_EQ(pass_stream.draws[1].sort_key, rf::core::pack_sort_key(1, 0, 1, 0, 1));

    SceneBuf pipelines;
    pipelines.scene.camera = empty_camera();
    pipelines.materials.push_back(material(rf::core::EBlendMode::Premultiplied));
    pipelines.materials.push_back(material(rf::core::EBlendMode::Alpha));
    pipelines.sprites.push_back(sprite_at(0, 1, 1.0f));
    pipelines.sprites.push_back(sprite_at(1, 1, 2.0f));
    pipelines.bind();
    StreamBuf pipeline_stream(2, 2);
    ASSERT_EQ(build(pipelines.scene, pipeline_stream.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(pipeline_stream.draws[0].pipeline.index, 1u);
    EXPECT_EQ(pipeline_stream.draws[0].pipeline.generation, 1u);
    EXPECT_EQ(pipeline_stream.draws[1].pipeline.index, 2u);
    EXPECT_EQ(pipeline_stream.draws[0].sort_key, rf::core::pack_sort_key(1, 0, 1, 1, 0));
    EXPECT_EQ(pipeline_stream.draws[1].sort_key, rf::core::pack_sort_key(1, 0, 2, 0, 1));
}

TEST(CommandBuild, equal_sprite_keys_keep_input_order)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.sprites.push_back(sprite_at(0, 4, 1.0f));
    scene.sprites.push_back(sprite_at(0, 4, 2.0f));
    scene.bind();
    StreamBuf storage(1, 2);
    ASSERT_EQ(build(scene.scene, storage.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.stream.draw_count, 1u);
    EXPECT_EQ(bits(storage.instances[0].world_tx), bits(1.0f));
    EXPECT_EQ(bits(storage.instances[1].world_tx), bits(2.0f));
}

TEST(CommandBuild, layer_blend_and_material_index_limits)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.sprites.push_back(sprite_at(0, 1, 1.0f));
    scene.sprites[0].layer = 255;
    scene.bind();
    StreamBuf storage(1, 1);
    ASSERT_EQ(build(scene.scene, storage.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.draws[0].sort_key, rf::core::pack_sort_key(0, 255, 0, 0, 0));

    scene.sprites[0].layer = 256;
    scene.bind();
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);

    scene.sprites[0].layer = 0;
    scene.materials[0].blend = static_cast<rf::core::EBlendMode>(0);
    scene.bind();
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);

    scene.materials[0].blend = rf::core::EBlendMode::Opaque;
    scene.materials.resize(65536, material(rf::core::EBlendMode::Opaque));
    scene.sprites[0].material = rf::core::MaterialHandle{65535u, 1};
    scene.bind();
    ASSERT_EQ(build(scene.scene, storage.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(storage.draws[0].material.index, 65535u);
    EXPECT_EQ(storage.draws[0].sort_key, rf::core::pack_sort_key(0, 0, 0, 65535u, 0));

    scene.materials.resize(65537, material(rf::core::EBlendMode::Opaque));
    scene.sprites[0].material = rf::core::MaterialHandle{65536u, 1};
    scene.sprites[0].layer = 256;
    scene.bind();
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);

    scene.sprites[0].layer = 0;
    scene.bind();
    expect_failure(rf::core::EStatus::OutOfCapacity, scene.scene, storage);
}

TEST(CommandBuild, sequence_holds_65536_draws_and_rejects_one_more)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.resize(256, material(rf::core::EBlendMode::Opaque));
    scene.sprites.reserve(256u * 256u);

    for (std::uint32_t layer = 0; layer < 256; ++layer)
    {
        for (std::uint32_t material_index = 0; material_index < 256; ++material_index)
        {
            rf::core::SpriteInstance sprite = sprite_at(material_index, 0, 1.0f);
            sprite.layer = layer;
            scene.sprites.push_back(sprite);
        }
    }

    scene.bind();
    StreamBuf full(65536, 65536);
    ASSERT_EQ(build(scene.scene, full.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(full.stream.draw_count, 65536u);
    EXPECT_EQ(full.stream.stats.batch_count, 65536u);
    EXPECT_EQ(full.draws.front().sort_key, rf::core::pack_sort_key(0, 0, 0, 0, 0));
    EXPECT_EQ(full.draws.back().sort_key, rf::core::pack_sort_key(0, 255, 0, 255, 65535u));

    scene.materials.resize(257, material(rf::core::EBlendMode::Opaque));

    for (std::uint32_t layer = 0; layer < 256; ++layer)
    {
        rf::core::SpriteInstance sprite = sprite_at(256, 0, 1.0f);
        sprite.layer = layer;
        scene.sprites.push_back(sprite);
    }

    scene.bind();
    StreamBuf overflow(70000, 70000);
    expect_failure(rf::core::EStatus::OutOfCapacity, scene.scene, overflow);
}

TEST(CommandBuild, hash_skips_ranges_used_capacity_and_pointers)
{
    rf::core::CommandStream left{};
    rf::core::CommandStream right{};
    left.stats.ranges_used = 1;
    right.stats.ranges_used = 7;
    left.draw_capacity = 3;
    right.draw_capacity = 9;
    rf::core::DrawSpritesCommand draw{};
    left.draws = &draw;
    EXPECT_EQ(left.command_hash(), right.command_hash());
    EXPECT_NE(left.command_hash(), empty_scene_hash());

    right.stats.clipped_lights = 1;
    EXPECT_NE(left.command_hash(), right.command_hash());
    right.stats.clipped_lights = 0;
    right.stats.sprite_count = 1;
    EXPECT_NE(left.command_hash(), right.command_hash());
}

TEST(CommandBuild, non_finite_transform_is_invalid_argument)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.sprites.push_back(sprite_at(0, 1, 1.0f));
    scene.sprites[0].scale_x = 1.0e30f;
    scene.sprites[0].width = 1.0e30f;
    scene.bind();
    StreamBuf storage(1, 1);
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);
}

TEST(CommandBuild, rejected_scenes_follow_check_order)
{
    SceneBuf scene;
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.sprites.push_back(sprite_at(0, 1, 1.0f));
    scene.scene.sprite_count = 1;
    scene.scene.sprite_capacity = 0;
    scene.scene.positions = nullptr;
    StreamBuf storage(1, 1);
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);

    scene.scene.camera = empty_camera();
    scene.bind();
    scene.scene.sprite_capacity = 1;
    scene.scene.positions = nullptr;
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);

    scene.bind();
    scene.scene.material_count = 1;
    scene.scene.material_capacity = 0;
    scene.scene.materials = nullptr;
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);

    scene.bind();
    scene.sprites[0].x = std::numeric_limits<float>::quiet_NaN();
    scene.sprites[0].material.generation = 0;
    scene.bind();
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);

    scene.sprites[0].x = 1.0f;
    scene.sprites[0].material.generation = 0;
    scene.scene.camera = {};
    scene.bind();
    scene.scene.camera = {};
    expect_failure(rf::core::EStatus::StaleHandle, scene.scene, storage);

    scene.sprites[0].material.generation = 1;
    scene.scene.camera = empty_camera();
    scene.scene.camera.aspect = 0.0f;
    scene.bind();
    scene.scene.camera.aspect = 0.0f;
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);

    scene.scene.camera = empty_camera();
    scene.scene.camera.half_extent_y = -0.0f;
    scene.bind();
    scene.scene.camera.half_extent_y = -0.0f;
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);

    scene.scene.camera = empty_camera();
    scene.scene.camera.viewport_width = 0;
    scene.bind();
    scene.scene.camera.viewport_width = 0;
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);

    scene.scene.camera = empty_camera();
    scene.scene.camera.clear_a = std::numeric_limits<float>::quiet_NaN();
    scene.bind();
    scene.scene.camera.clear_a = std::numeric_limits<float>::quiet_NaN();
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);

    scene.scene.camera = empty_camera();
    scene.scene.camera.center_x = std::numeric_limits<float>::infinity();
    scene.bind();
    scene.scene.camera.center_x = std::numeric_limits<float>::infinity();
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);

    scene.scene.camera = empty_camera();
    scene.scene.camera.half_extent_y = std::numeric_limits<float>::min();
    scene.scene.camera.aspect = std::numeric_limits<float>::min();
    scene.bind();
    scene.scene.camera.half_extent_y = std::numeric_limits<float>::min();
    scene.scene.camera.aspect = std::numeric_limits<float>::min();
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, storage);

    scene.scene.camera = empty_camera();
    scene.bind();
    StreamBuf null_instances(1, 1);
    null_instances.stream.instances = nullptr;
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, null_instances);

    StreamBuf null_draws(1, 1);
    null_draws.stream.draws = nullptr;
    expect_failure(rf::core::EStatus::InvalidArgument, scene.scene, null_draws);

    scene.sprites.push_back(sprite_at(0, 2, 2.0f));
    scene.sprites[1].layer = 1;
    scene.bind();
    StreamBuf capacity_before_null(1, 2);
    capacity_before_null.stream.draws = nullptr;
    expect_failure(rf::core::EStatus::OutOfCapacity, scene.scene, capacity_before_null);
}

TEST(CommandBuild, one_thread_matches_n_threads)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.materials.push_back(material(rf::core::EBlendMode::Alpha));
    scene.materials.push_back(material(rf::core::EBlendMode::Premultiplied));

    for (std::uint32_t index = 0; index < 17u; ++index)
    {
        rf::core::SpriteInstance sprite =
            sprite_at(index % 3u,
                      100u - index,
                      index == 0u ? -0.0f : static_cast<float>(index) * 0.5f);
        sprite.rotation = static_cast<float>(index) * 0.17f;
        sprite.layer = index % 3u;
        sprite.entity_generation = index;
        scene.sprites.push_back(sprite);
    }

    scene.bind();
    ASSERT_GT(scene.sprites.size(), 8u);
    StreamBuf one(17u, 17u);
    StreamBuf eight(17u, 17u);
    ASSERT_EQ(build_at(scene.scene, 1u, one.stream), rf::core::EStatus::Ok);
    ASSERT_EQ(build_at(scene.scene, 8u, eight.stream), rf::core::EStatus::Ok);
    expect_same_commands(one.stream, eight.stream);
    EXPECT_EQ(one.stream.stats.ranges_used, 1u);
    EXPECT_EQ(eight.stream.stats.ranges_used, 8u);
    EXPECT_EQ(one.stream.draw_capacity, 17u);
    EXPECT_EQ(eight.stream.instance_capacity, 17u);
    EXPECT_GT(one.stream.draw_count, 1u);
    const std::uint64_t first_hash = one.stream.command_hash();
    one.stream.stats.ranges_used = 99u;
    EXPECT_EQ(one.stream.command_hash(), first_hash);
    one.stream.stats.ranges_used = 1u;

    std::vector<std::unique_ptr<unsigned char[]>> holes;
    holes.reserve(64u);

    for (int hole = 0; hole < 64; ++hole)
    {
        holes.push_back(std::make_unique<unsigned char[]>(static_cast<std::size_t>(128 + hole)));
    }

    holes.clear();
    StreamBuf one_again(17u, 17u);
    StreamBuf eight_again(17u, 17u);
    ASSERT_EQ(build_at(scene.scene, 1u, one_again.stream), rf::core::EStatus::Ok);
    ASSERT_EQ(build_at(scene.scene, 8u, eight_again.stream), rf::core::EStatus::Ok);
    expect_same_commands(one_again.stream, eight_again.stream);
    EXPECT_EQ(one_again.stream.command_hash(), first_hash);
    EXPECT_EQ(one_again.stream.stats.ranges_used, 1u);
    EXPECT_EQ(eight_again.stream.stats.ranges_used, 8u);

    const std::uint32_t thread_counts[] = {1u, 2u, 3u, 7u, 8u, 9u, 17u, 18u, 64u};

    for (const std::uint32_t threads : thread_counts)
    {
        for (int repeat = 0; repeat < 3; ++repeat)
        {
            StreamBuf built(17u, 17u);
            ASSERT_EQ(build_at(scene.scene, threads, built.stream), rf::core::EStatus::Ok);
            expect_same_commands(one.stream, built.stream);
            const std::uint32_t expected_ranges = threads < 17u ? threads : 17u;
            EXPECT_EQ(built.stream.stats.ranges_used, expected_ranges);
        }
    }

    SceneBuf empty;
    empty.scene.camera = empty_camera();
    empty.bind();
    StreamBuf empty_one(0u, 0u);
    StreamBuf empty_eight(0u, 0u);
    ASSERT_EQ(build_at(empty.scene, 1u, empty_one.stream), rf::core::EStatus::Ok);
    ASSERT_EQ(build_at(empty.scene, 8u, empty_eight.stream), rf::core::EStatus::Ok);
    expect_same_commands(empty_one.stream, empty_eight.stream);
    EXPECT_EQ(empty_one.stream.stats.ranges_used, 0u);
    EXPECT_EQ(empty_eight.stream.stats.ranges_used, 0u);
    EXPECT_EQ(empty_one.stream.command_hash(), empty_scene_hash());
}

TEST(CommandBuild, axis_aligned_one_thread_matches_n_threads)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));

    constexpr std::uint32_t k_count = 64;

    for (std::uint32_t index = 0; index < k_count; ++index)
    {
        scene.sprites.push_back(sprite_at(index % 3u, index + 1u, static_cast<float>(index)));
    }

    scene.bind();
    StreamBuf one(k_count, k_count);
    ASSERT_EQ(build_at(scene.scene, 1u, one.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(one.stream.draw_count, 3u);
    EXPECT_EQ(one.stream.stats.ranges_used, 1u);

    const std::uint32_t thread_counts[] = {2u, 3u, 4u, 7u, 8u, 17u, 64u};

    for (const std::uint32_t threads : thread_counts)
    {
        StreamBuf built(k_count, k_count);
        ASSERT_EQ(build_at(scene.scene, threads, built.stream), rf::core::EStatus::Ok);
        expect_same_commands(one.stream, built.stream);
        EXPECT_EQ(built.stream.stats.ranges_used, threads);
    }

    SceneBuf gap;
    gap.scene.camera = empty_camera();
    gap.materials.push_back(material(rf::core::EBlendMode::Opaque));
    gap.materials.push_back(material(rf::core::EBlendMode::Opaque));
    gap.materials.push_back(material(rf::core::EBlendMode::Opaque));
    const std::uint32_t gap_materials[] = {0u, 2u, 0u, 2u, 0u};

    for (std::uint32_t index = 0; index < 5u; ++index)
    {
        gap.sprites.push_back(
            sprite_at(gap_materials[index], index + 1u, static_cast<float>(index)));
    }

    gap.bind();
    StreamBuf gap_one(2u, 5u);
    StreamBuf gap_four(2u, 5u);
    ASSERT_EQ(build_at(gap.scene, 1u, gap_one.stream), rf::core::EStatus::Ok);
    ASSERT_EQ(build_at(gap.scene, 4u, gap_four.stream), rf::core::EStatus::Ok);
    expect_same_commands(gap_one.stream, gap_four.stream);
    EXPECT_EQ(gap_one.stream.draw_count, 2u);
    EXPECT_EQ(gap_four.stream.stats.ranges_used, 4u);
}

TEST(CommandBuild, axis_aligned_non_finite_product_leaves_stream)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));

    for (std::uint32_t index = 0; index < 8u; ++index)
    {
        scene.sprites.push_back(sprite_at(0u, index + 1u, static_cast<float>(index)));
    }

    scene.sprites[5].scale_x = 1.0e30f;
    scene.sprites[5].width = 1.0e30f;
    scene.bind();
    StreamBuf storage(1, 8);
    mark(storage.stream);
    storage.instances[0].world_tx = 42.0f;
    const rf::core::CommandStream before = storage.stream;
    EXPECT_EQ(build_at(scene.scene, 4u, storage.stream), rf::core::EStatus::InvalidArgument);
    expect_unchanged(before, storage.stream);
    EXPECT_EQ(bits(storage.instances[0].world_tx), bits(42.0f));
}

namespace
{
    std::uint32_t pipeline_of(rf::core::EBlendMode blend)
    {
        if (blend == rf::core::EBlendMode::Alpha)
        {
            return 1u;
        }

        if (blend == rf::core::EBlendMode::Premultiplied)
        {
            return 2u;
        }

        return 0u;
    }

    void expect_stable_instance_order(const SceneBuf& scene, const rf::core::CommandStream& stream)
    {
        struct Keyed
        {
            std::uint32_t index;
            rf::core::SpriteKey key;

            bool operator<(const Keyed& other) const
            {
                return key < other.key;
            }
        };

        std::vector<Keyed> order(scene.sprites.size());

        for (std::uint32_t index = 0; index < order.size(); ++index)
        {
            const rf::core::SpriteInstance& sprite = scene.sprites[index];
            const rf::core::EBlendMode blend = scene.materials[sprite.material.index].blend;
            order[index].index = index;
            ASSERT_EQ(rf::core::sprite_key(sprite, blend, pipeline_of(blend), order[index].key),
                      rf::core::EStatus::Ok);
        }

        std::stable_sort(order.begin(), order.end());
        ASSERT_EQ(stream.instance_count, order.size());

        for (std::uint32_t index = 0; index < order.size(); ++index)
        {
            const rf::core::GpuSpriteInstance expected =
                expected_instance(scene.sprites[order[index].index]);
            const rf::core::GpuSpriteInstance& got = stream.instances[index];
            EXPECT_EQ(bits(got.world_xx), bits(expected.world_xx)) << index;
            EXPECT_EQ(bits(got.world_xy), bits(expected.world_xy)) << index;
            EXPECT_EQ(bits(got.world_yx), bits(expected.world_yx)) << index;
            EXPECT_EQ(bits(got.world_yy), bits(expected.world_yy)) << index;
            EXPECT_EQ(bits(got.world_tx), bits(expected.world_tx)) << index;
            EXPECT_EQ(bits(got.world_ty), bits(expected.world_ty)) << index;
        }

        std::uint32_t cursor = 0;
        std::uint32_t draw_index = 0;

        while (cursor < order.size())
        {
            const std::uint64_t hi = order[cursor].key.hi;
            const std::uint32_t begin = cursor;
            ++cursor;

            while (cursor < order.size() && order[cursor].key.hi == hi)
            {
                ++cursor;
            }

            ASSERT_LT(draw_index, stream.draw_count);
            EXPECT_EQ(stream.draws[draw_index].first_instance, begin);
            EXPECT_EQ(stream.draws[draw_index].instance_count, cursor - begin);
            ++draw_index;
        }

        EXPECT_EQ(draw_index, stream.draw_count);
    }
} // namespace

TEST(CommandBuild, grouped_bins_match_stable_order)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.materials.push_back(material(rf::core::EBlendMode::Alpha));
    scene.materials.push_back(material(rf::core::EBlendMode::Premultiplied));
    constexpr std::uint32_t k_count = 80;
    const std::uint32_t materials[] = {0u, 2u, 3u};

    for (std::uint32_t index = 0; index < k_count; ++index)
    {
        rf::core::SpriteInstance sprite =
            sprite_at(materials[index % 3u], index + 1u, static_cast<float>(index));
        sprite.layer = (index % 3u) * 2u;
        sprite.rotation = (index % 2u) == 0u ? 0.0f : 0.15f * static_cast<float>(index + 1u);
        scene.sprites.push_back(sprite);
    }

    scene.bind();
    StreamBuf one(k_count, k_count);
    ASSERT_EQ(build_at(scene.scene, 1u, one.stream), rf::core::EStatus::Ok);
    expect_stable_instance_order(scene, one.stream);
    EXPECT_EQ(one.stream.stats.ranges_used, 1u);
    const std::uint32_t thread_counts[] = {2u, 3u, 4u, 8u, 17u};

    for (const std::uint32_t threads : thread_counts)
    {
        StreamBuf built(k_count, k_count);
        ASSERT_EQ(build_at(scene.scene, threads, built.stream), rf::core::EStatus::Ok);
        expect_same_commands(one.stream, built.stream);
        EXPECT_EQ(built.stream.stats.ranges_used, threads);
    }

    SceneBuf flat;
    flat.scene.camera = empty_camera();
    flat.materials.push_back(material(rf::core::EBlendMode::Opaque));
    flat.materials.push_back(material(rf::core::EBlendMode::Opaque));
    flat.materials.push_back(material(rf::core::EBlendMode::Alpha));

    for (std::uint32_t index = 0; index < 32u; ++index)
    {
        rf::core::SpriteInstance sprite = sprite_at(index % 2u == 0u ? 0u : 2u, index + 1u, 1.0f);
        sprite.layer = index % 2u == 0u ? 0u : 3u;
        flat.sprites.push_back(sprite);
    }

    flat.bind();
    StreamBuf flat_one(32u, 32u);
    StreamBuf flat_eight(32u, 32u);
    ASSERT_EQ(build_at(flat.scene, 1u, flat_one.stream), rf::core::EStatus::Ok);
    ASSERT_EQ(build_at(flat.scene, 8u, flat_eight.stream), rf::core::EStatus::Ok);
    expect_stable_instance_order(flat, flat_one.stream);
    expect_same_commands(flat_one.stream, flat_eight.stream);
    EXPECT_GT(flat_one.stream.draw_count, 1u);
}

TEST(CommandBuild, grouped_rotation_product_leaves_stream)
{
    SceneBuf scene;
    scene.scene.camera = empty_camera();
    scene.materials.push_back(material(rf::core::EBlendMode::Opaque));
    scene.materials.push_back(material(rf::core::EBlendMode::Alpha));

    for (std::uint32_t index = 0; index < 8u; ++index)
    {
        rf::core::SpriteInstance sprite =
            sprite_at(index % 2u, index + 1u, static_cast<float>(index));
        sprite.layer = index % 2u;
        sprite.rotation = 0.2f;
        scene.sprites.push_back(sprite);
    }

    scene.sprites[5].scale_x = 1.0e30f;
    scene.sprites[5].width = 1.0e30f;
    scene.bind();
    StreamBuf storage(8, 8);
    mark(storage.stream);
    storage.instances[0].world_tx = 42.0f;
    const rf::core::CommandStream before = storage.stream;
    EXPECT_EQ(build_at(scene.scene, 4u, storage.stream), rf::core::EStatus::InvalidArgument);
    expect_unchanged(before, storage.stream);
    EXPECT_EQ(bits(storage.instances[0].world_tx), bits(42.0f));
}
