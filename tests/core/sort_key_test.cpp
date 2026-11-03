#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <rf/rf.hpp>
#include <type_traits>

static_assert(std::is_trivially_copyable_v<rf::core::SortKey>);
static_assert(std::is_trivially_destructible_v<rf::core::SortKey>);
static_assert(std::is_trivially_copyable_v<rf::core::SpriteKey>);
static_assert(std::is_trivially_destructible_v<rf::core::SpriteKey>);
static_assert(std::is_member_function_pointer_v<decltype(&rf::core::SortKey::operator<)>);
static_assert(std::is_member_function_pointer_v<decltype(&rf::core::SortKey::operator==)>);
static_assert(std::is_member_function_pointer_v<decltype(&rf::core::SpriteKey::operator<)>);
static_assert(std::is_member_function_pointer_v<decltype(&rf::core::SpriteKey::operator==)>);

namespace
{
    constexpr rf::core::SortKey k_mixed_sort =
        rf::core::pack_sort_key(0x11, 0x22, 0x3344, 0x5566, 0x7788);
    constexpr rf::core::SpriteKey k_mixed_sprite =
        rf::core::pack_sprite_key(0xab, 0xcd, 0x1234, 0x89abcdefu, 0x01234567u, 0xfedcba98u);

    constexpr bool sort_fields_match(rf::core::SortKey key,
                                     std::uint8_t pass,
                                     std::uint8_t layer,
                                     std::uint16_t pipeline_index,
                                     std::uint16_t material_index,
                                     std::uint16_t sequence)
    {
        std::uint8_t got_pass = 0;
        std::uint8_t got_layer = 0;
        std::uint16_t got_pipeline = 0;
        std::uint16_t got_material = 0;
        std::uint16_t got_sequence = 0;
        rf::core::unpack_sort_key(key,
                                  got_pass,
                                  got_layer,
                                  got_pipeline,
                                  got_material,
                                  got_sequence);
        return got_pass == pass && got_layer == layer && got_pipeline == pipeline_index &&
               got_material == material_index && got_sequence == sequence;
    }

    constexpr bool sprite_fields_match(rf::core::SpriteKey key,
                                       std::uint8_t pass,
                                       std::uint8_t layer,
                                       std::uint16_t pipeline_index,
                                       std::uint32_t material_index,
                                       std::uint32_t entity_index,
                                       std::uint32_t entity_generation)
    {
        std::uint8_t got_pass = 0;
        std::uint8_t got_layer = 0;
        std::uint16_t got_pipeline = 0;
        std::uint32_t got_material = 0;
        std::uint32_t got_entity = 0;
        std::uint32_t got_generation = 0;
        rf::core::unpack_sprite_key(key,
                                    got_pass,
                                    got_layer,
                                    got_pipeline,
                                    got_material,
                                    got_entity,
                                    got_generation);
        return got_pass == pass && got_layer == layer && got_pipeline == pipeline_index &&
               got_material == material_index && got_entity == entity_index &&
               got_generation == entity_generation;
    }

    static_assert(k_mixed_sort.value == ((std::uint64_t{0x11} << 56) | (std::uint64_t{0x22} << 48) |
                                         (std::uint64_t{0x3344} << 32) |
                                         (std::uint64_t{0x5566} << 16) | std::uint64_t{0x7788}));
    static_assert(sort_fields_match(k_mixed_sort, 0x11, 0x22, 0x3344, 0x5566, 0x7788));
    static_assert(sort_fields_match(rf::core::pack_sort_key(0, 0, 0, 0, 0), 0, 0, 0, 0, 0));
    static_assert(sort_fields_match(rf::core::pack_sort_key(1, 1, 1, 1, 1), 1, 1, 1, 1, 1));
    static_assert(sort_fields_match(rf::core::pack_sort_key(0xff, 0xff, 0xffff, 0xffff, 0xffff),
                                    0xff,
                                    0xff,
                                    0xffff,
                                    0xffff,
                                    0xffff));
    static_assert((rf::core::pack_sort_key(0, 0, 0, 0, 1).value & 0xffffu) == 1u);
    static_assert((rf::core::pack_sort_key(0, 0, 0, 1, 0).value & 0xffffu) == 0u);
    static_assert(rf::core::pack_sort_key(0, 0, 0, 0, 0).value == 0u);
    static_assert(rf::core::pack_sort_key(1, 0, 0, 0, 0).value == (std::uint64_t{1} << 56));
    static_assert(rf::core::pack_sort_key(0, 1, 0, 0, 0).value == (std::uint64_t{1} << 48));
    static_assert(rf::core::pack_sort_key(0, 0, 1, 0, 0).value == (std::uint64_t{1} << 32));
    static_assert(rf::core::pack_sort_key(0, 0, 0, 1, 0).value == (std::uint64_t{1} << 16));

    static_assert(k_mixed_sprite.hi ==
                  ((std::uint64_t{0xab} << 56) | (std::uint64_t{0xcd} << 48) |
                   (std::uint64_t{0x1234} << 32) | std::uint64_t{0x89abcdefu}));
    static_assert(k_mixed_sprite.lo ==
                  ((std::uint64_t{0x01234567u} << 32) | std::uint64_t{0xfedcba98u}));
    static_assert(sprite_fields_match(k_mixed_sprite,
                                      0xab,
                                      0xcd,
                                      0x1234,
                                      0x89abcdefu,
                                      0x01234567u,
                                      0xfedcba98u));
    static_assert(
        sprite_fields_match(rf::core::pack_sprite_key(0, 0, 0, 0, 0, 0), 0, 0, 0, 0, 0, 0));
    static_assert(
        sprite_fields_match(rf::core::pack_sprite_key(1, 1, 1, 1, 1, 1), 1, 1, 1, 1, 1, 1));
    static_assert(sprite_fields_match(
        rf::core::pack_sprite_key(0xff, 0xff, 0xffff, 0xffffffffu, 0xffffffffu, 0xffffffffu),
        0xff,
        0xff,
        0xffff,
        0xffffffffu,
        0xffffffffu,
        0xffffffffu));

    constexpr rf::core::SortKey k_sort_zero = rf::core::pack_sort_key(0, 0, 0, 0, 0);
    constexpr rf::core::SortKey k_sort_one = rf::core::pack_sort_key(0, 0, 0, 0, 1);
    static_assert(k_sort_zero < k_sort_one);
    static_assert(!(k_sort_one < k_sort_zero));
    static_assert(!(k_sort_zero == k_sort_one));
    static_assert(k_sort_zero == rf::core::pack_sort_key(0, 0, 0, 0, 0));
    static_assert(rf::core::SortKey{}.value == 0u);
    static_assert(rf::core::SpriteKey{}.hi == 0u);
    static_assert(rf::core::SpriteKey{}.lo == 0u);

    // Pass outranks layer, layer outranks pipeline, pipeline outranks material,
    // and material outranks sequence. A larger low field must not invert a higher one.
    static_assert(rf::core::pack_sort_key(0, 0xff, 0xffff, 0xffff, 0xffff) <
                  rf::core::pack_sort_key(1, 0, 0, 0, 0));
    static_assert(rf::core::pack_sort_key(0, 0, 0xffff, 0xffff, 0xffff) <
                  rf::core::pack_sort_key(0, 1, 0, 0, 0));
    static_assert(rf::core::pack_sort_key(0, 0, 0, 0xffff, 0xffff) <
                  rf::core::pack_sort_key(0, 0, 1, 0, 0));
    static_assert(rf::core::pack_sort_key(0, 0, 0, 0, 0xffff) <
                  rf::core::pack_sort_key(0, 0, 0, 1, 0));

    static_assert(
        rf::core::pack_sprite_key(0, 0xff, 0xffff, 0xffffffffu, 0xffffffffu, 0xffffffffu) <
        rf::core::pack_sprite_key(1, 0, 0, 0, 0, 0));
    static_assert(rf::core::pack_sprite_key(0, 0, 0xffff, 0xffffffffu, 0xffffffffu, 0xffffffffu) <
                  rf::core::pack_sprite_key(0, 1, 0, 0, 0, 0));
    static_assert(rf::core::pack_sprite_key(0, 0, 0, 0xffffffffu, 0xffffffffu, 0xffffffffu) <
                  rf::core::pack_sprite_key(0, 0, 1, 0, 0, 0));
    static_assert(rf::core::pack_sprite_key(0, 0, 0, 0, 0xffffffffu, 0xffffffffu) <
                  rf::core::pack_sprite_key(0, 0, 0, 1, 0, 0));
    static_assert(rf::core::pack_sprite_key(0, 0, 0, 0, 0, 0xffffffffu) <
                  rf::core::pack_sprite_key(0, 0, 0, 0, 1, 0));

    rf::core::SpriteInstance sprite_with(std::uint32_t layer,
                                         std::uint32_t material_index,
                                         std::uint32_t entity_index,
                                         std::uint32_t entity_generation)
    {
        rf::core::SpriteInstance sprite{};
        sprite.layer = layer;
        sprite.material = rf::core::MaterialHandle{material_index, 1};
        sprite.entity_index = entity_index;
        sprite.entity_generation = entity_generation;
        sprite.x = 3.0f;
        sprite.y = 4.0f;
        sprite.rotation = 0.5f;
        sprite.scale_x = 2.0f;
        sprite.scale_y = 2.0f;
        sprite.width = 8.0f;
        sprite.height = 9.0f;
        sprite.uv_rect[0] = 0.0f;
        sprite.uv_rect[1] = 0.0f;
        sprite.uv_rect[2] = 1.0f;
        sprite.uv_rect[3] = 1.0f;
        sprite.color[0] = 1.0f;
        sprite.color[1] = 1.0f;
        sprite.color[2] = 1.0f;
        sprite.color[3] = 1.0f;
        return sprite;
    }

    rf::core::SpriteKey must_sprite_key(const rf::core::SpriteInstance& sprite,
                                        rf::core::EBlendMode blend,
                                        std::uint32_t pipeline_index)
    {
        rf::core::SpriteKey key{};
        EXPECT_EQ(rf::core::sprite_key(sprite, blend, pipeline_index, key), rf::core::EStatus::Ok);
        return key;
    }
} // namespace

TEST(SortKey, less_than_is_a_member)
{
    constexpr rf::core::SortKey low = rf::core::pack_sort_key(0, 1, 2, 3, 4);
    constexpr rf::core::SortKey high = rf::core::pack_sort_key(0, 1, 2, 3, 5);

    EXPECT_LT(low, high);
    EXPECT_FALSE(high < low);
    EXPECT_FALSE(low == high);
    EXPECT_TRUE(low == rf::core::pack_sort_key(0, 1, 2, 3, 4));
}

TEST(SortKey, round_trips_through_bit_fields)
{
    EXPECT_TRUE(sort_fields_match(k_mixed_sort, 0x11, 0x22, 0x3344, 0x5566, 0x7788));
    EXPECT_TRUE(sort_fields_match(rf::core::pack_sort_key(0, 0, 0, 0, 0), 0, 0, 0, 0, 0));
    EXPECT_TRUE(sort_fields_match(rf::core::pack_sort_key(1, 1, 1, 1, 1), 1, 1, 1, 1, 1));
    EXPECT_TRUE(sort_fields_match(rf::core::pack_sort_key(0xff, 0xff, 0xffff, 0xffff, 0xffff),
                                  0xff,
                                  0xff,
                                  0xffff,
                                  0xffff,
                                  0xffff));

    const rf::core::SortKey again = rf::core::pack_sort_key(0x11, 0x22, 0x3344, 0x5566, 0x7788);
    EXPECT_EQ(again, k_mixed_sort);
}

TEST(SortKey, two_batches_differ_in_the_low_16_bits)
{
    constexpr std::uint8_t pass = 1;
    constexpr std::uint8_t layer = 4;
    constexpr std::uint16_t pipeline = 7;
    constexpr std::uint16_t material = 9;

    const rf::core::SortKey first = rf::core::pack_sort_key(pass, layer, pipeline, material, 0);
    const rf::core::SortKey second = rf::core::pack_sort_key(pass, layer, pipeline, material, 1);
    const rf::core::SortKey third = rf::core::pack_sort_key(pass, layer, pipeline, material, 2);
    const rf::core::SortKey last = rf::core::pack_sort_key(pass, layer, pipeline, material, 0xffff);

    EXPECT_NE(first.value & 0xffffu, second.value & 0xffffu);
    EXPECT_NE(second.value & 0xffffu, third.value & 0xffffu);
    EXPECT_EQ(first.value >> 16, second.value >> 16);
    EXPECT_EQ(first.value & 0xffffu, 0u);
    EXPECT_EQ(second.value & 0xffffu, 1u);
    EXPECT_EQ(third.value & 0xffffu, 2u);
    EXPECT_EQ(last.value & 0xffffu, 0xffffu);
    EXPECT_LT(first, second);
    EXPECT_LT(second, third);
    EXPECT_LT(third, last);
}

TEST(SortKey, sort_pass_maps_blend_modes)
{
    std::uint8_t pass = 0xab;
    EXPECT_EQ(rf::core::sort_pass(rf::core::EBlendMode::Opaque, pass), rf::core::EStatus::Ok);
    EXPECT_EQ(pass, 0u);

    EXPECT_EQ(rf::core::sort_pass(rf::core::EBlendMode::Alpha, pass), rf::core::EStatus::Ok);
    EXPECT_EQ(pass, 1u);

    EXPECT_EQ(rf::core::sort_pass(rf::core::EBlendMode::Premultiplied, pass),
              rf::core::EStatus::Ok);
    EXPECT_EQ(pass, 1u);

    pass = 0xab;
    EXPECT_EQ(rf::core::sort_pass(static_cast<rf::core::EBlendMode>(0), pass),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(pass, 0xabu);

    EXPECT_EQ(rf::core::sort_pass(static_cast<rf::core::EBlendMode>(4), pass),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(pass, 0xabu);

    EXPECT_EQ(rf::core::sort_pass(static_cast<rf::core::EBlendMode>(255), pass),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(pass, 0xabu);
}

TEST(SpriteKey, less_than_is_a_member)
{
    constexpr rf::core::SpriteKey low = rf::core::pack_sprite_key(0, 1, 2, 3, 4, 5);
    constexpr rf::core::SpriteKey high = rf::core::pack_sprite_key(0, 1, 2, 3, 4, 6);

    EXPECT_LT(low, high);
    EXPECT_FALSE(high < low);
    EXPECT_FALSE(low == high);
    EXPECT_TRUE(low == rf::core::pack_sprite_key(0, 1, 2, 3, 4, 5));
}

TEST(SpriteKey, round_trips_through_bit_fields)
{
    EXPECT_TRUE(sprite_fields_match(k_mixed_sprite,
                                    0xab,
                                    0xcd,
                                    0x1234,
                                    0x89abcdefu,
                                    0x01234567u,
                                    0xfedcba98u));
    EXPECT_TRUE(sprite_fields_match(rf::core::pack_sprite_key(0, 0, 0, 0, 0, 0), 0, 0, 0, 0, 0, 0));
    EXPECT_TRUE(sprite_fields_match(rf::core::pack_sprite_key(1, 1, 1, 1, 1, 1), 1, 1, 1, 1, 1, 1));
    EXPECT_TRUE(sprite_fields_match(
        rf::core::pack_sprite_key(0xff, 0xff, 0xffff, 0xffffffffu, 0xffffffffu, 0xffffffffu),
        0xff,
        0xff,
        0xffff,
        0xffffffffu,
        0xffffffffu,
        0xffffffffu));

    const rf::core::SpriteKey again =
        rf::core::pack_sprite_key(0xab, 0xcd, 0x1234, 0x89abcdefu, 0x01234567u, 0xfedcba98u);
    EXPECT_EQ(again, k_mixed_sprite);
}

TEST(SpriteKey, same_layer_and_material_orders_by_entity_then_generation)
{
    constexpr std::uint32_t layer = 3;
    constexpr std::uint32_t material = 8;
    constexpr std::uint32_t pipeline = 2;

    const rf::core::SpriteInstance low_index =
        sprite_with(layer, material, /*entity_index=*/1, /*entity_generation=*/50);
    const rf::core::SpriteInstance high_index =
        sprite_with(layer, material, /*entity_index=*/2, /*entity_generation=*/0);
    const rf::core::SpriteInstance same_index_low_gen =
        sprite_with(layer, material, /*entity_index=*/4, /*entity_generation=*/1);
    const rf::core::SpriteInstance same_index_high_gen =
        sprite_with(layer, material, /*entity_index=*/4, /*entity_generation=*/9);

    const rf::core::SpriteKey low_index_key =
        must_sprite_key(low_index, rf::core::EBlendMode::Opaque, pipeline);
    const rf::core::SpriteKey high_index_key =
        must_sprite_key(high_index, rf::core::EBlendMode::Opaque, pipeline);
    const rf::core::SpriteKey low_gen_key =
        must_sprite_key(same_index_low_gen, rf::core::EBlendMode::Opaque, pipeline);
    const rf::core::SpriteKey high_gen_key =
        must_sprite_key(same_index_high_gen, rf::core::EBlendMode::Opaque, pipeline);

    EXPECT_LT(low_index_key, high_index_key);
    EXPECT_LT(low_gen_key, high_gen_key);
    EXPECT_LT(high_index_key, low_gen_key);

    std::array<rf::core::SpriteKey, 4> many = {
        high_gen_key,
        low_index_key,
        high_index_key,
        low_gen_key,
    };
    std::stable_sort(many.begin(), many.end());
    EXPECT_EQ(many[0], low_index_key);
    EXPECT_EQ(many[1], high_index_key);
    EXPECT_EQ(many[2], low_gen_key);
    EXPECT_EQ(many[3], high_gen_key);
}

TEST(SpriteKey, pass_and_layer_outrank_entity_identity)
{
    const rf::core::SpriteInstance opaque_high_layer =
        sprite_with(255, 0, 0xffffffffu, 0xffffffffu);
    const rf::core::SpriteInstance alpha_low_layer = sprite_with(0, 0, 0, 0);
    const rf::core::SpriteKey opaque_key =
        must_sprite_key(opaque_high_layer, rf::core::EBlendMode::Opaque, 0);
    const rf::core::SpriteKey alpha_key =
        must_sprite_key(alpha_low_layer, rf::core::EBlendMode::Alpha, 0);

    EXPECT_LT(opaque_key, alpha_key);

    const rf::core::SpriteInstance layer_zero =
        sprite_with(0, 0xffffffffu, 0xffffffffu, 0xffffffffu);
    const rf::core::SpriteInstance layer_one = sprite_with(1, 0, 0, 0);
    EXPECT_LT(must_sprite_key(layer_zero, rf::core::EBlendMode::Opaque, 0xffff),
              must_sprite_key(layer_one, rf::core::EBlendMode::Opaque, 0));
}

TEST(SpriteKey, alpha_and_premultiplied_share_a_pass)
{
    const rf::core::SpriteInstance sprite = sprite_with(6, 11, 13, 17);
    const rf::core::SpriteKey alpha = must_sprite_key(sprite, rf::core::EBlendMode::Alpha, 19);
    const rf::core::SpriteKey premultiplied =
        must_sprite_key(sprite, rf::core::EBlendMode::Premultiplied, 19);

    EXPECT_EQ(alpha, premultiplied);
    EXPECT_FALSE(alpha < premultiplied);
    EXPECT_FALSE(premultiplied < alpha);
}

TEST(SpriteKey, material_generation_and_transform_are_not_key_fields)
{
    rf::core::SpriteInstance first = sprite_with(1, 42, 7, 8);
    rf::core::SpriteInstance second = first;
    second.material.generation = 99;
    second.x = -0.0f;
    second.y = 100.0f;
    second.rotation = 1.25f;
    second.color[3] = 0.25f;
    second.uv_rect[2] = 0.5f;

    const rf::core::SpriteKey first_key = must_sprite_key(first, rf::core::EBlendMode::Opaque, 3);
    const rf::core::SpriteKey second_key = must_sprite_key(second, rf::core::EBlendMode::Opaque, 3);
    EXPECT_EQ(first_key, second_key);

    const rf::core::SpriteKey again = must_sprite_key(first, rf::core::EBlendMode::Opaque, 3);
    EXPECT_EQ(again, first_key);
}

TEST(SpriteKey, zero_one_and_max_fields)
{
    const rf::core::SpriteKey zero =
        must_sprite_key(sprite_with(0, 0, 0, 0), rf::core::EBlendMode::Opaque, 0);
    EXPECT_EQ(zero, rf::core::SpriteKey{});
    EXPECT_TRUE(sprite_fields_match(zero, 0, 0, 0, 0, 0, 0));

    const rf::core::SpriteKey one =
        must_sprite_key(sprite_with(1, 1, 1, 1), rf::core::EBlendMode::Alpha, 1);
    EXPECT_TRUE(sprite_fields_match(one, 1, 1, 1, 1, 1, 1));

    const rf::core::SpriteKey max_key =
        must_sprite_key(sprite_with(255, 0xffffffffu, 0xffffffffu, 0xffffffffu),
                        rf::core::EBlendMode::Premultiplied,
                        0xffff);
    EXPECT_TRUE(
        sprite_fields_match(max_key, 1, 255, 0xffff, 0xffffffffu, 0xffffffffu, 0xffffffffu));
}

TEST(SpriteKey, rejected_input_leaves_the_key_unchanged)
{
    const rf::core::SpriteKey sentinel = rf::core::pack_sprite_key(9, 8, 7, 6, 5, 4);
    rf::core::SpriteInstance sprite = sprite_with(1, 2, 3, 4);

    rf::core::SpriteKey out = sentinel;
    EXPECT_EQ(rf::core::sprite_key(sprite, static_cast<rf::core::EBlendMode>(0), 0, out),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(out, sentinel);

    sprite.layer = 256;
    out = sentinel;
    EXPECT_EQ(rf::core::sprite_key(sprite, rf::core::EBlendMode::Opaque, 0, out),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(out, sentinel);

    sprite.layer = 255;
    out = sentinel;
    EXPECT_EQ(rf::core::sprite_key(sprite, rf::core::EBlendMode::Opaque, 65536u, out),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(out, sentinel);

    out = sentinel;
    EXPECT_EQ(rf::core::sprite_key(sprite, rf::core::EBlendMode::Opaque, 65535u, out),
              rf::core::EStatus::Ok);
    EXPECT_TRUE(sprite_fields_match(out, 0, 255, 65535u, 2, 3, 4));
    EXPECT_NE(out, sentinel);
}
