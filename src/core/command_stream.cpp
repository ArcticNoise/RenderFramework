#include <bit>
#include <cstdint>
#include <rf/core/ECommandType.hpp>
#include <rf/core/command_stream.hpp>
#include <rf/core/draw_sprites_command.hpp>
#include <rf/core/gpu_sprite_instance.hpp>
#include <rf/core/light_tile.hpp>

namespace
{
    constexpr std::uint64_t k_fnv_offset = 14695981039346656037ull;
    constexpr std::uint64_t k_fnv_prime = 1099511628211ull;

    void fnv_byte(std::uint64_t& hash, std::uint8_t byte)
    {
        hash ^= static_cast<std::uint64_t>(byte);
        hash *= k_fnv_prime;
    }

    void fnv_u32(std::uint64_t& hash, std::uint32_t value)
    {
        fnv_byte(hash, static_cast<std::uint8_t>(value));
        fnv_byte(hash, static_cast<std::uint8_t>(value >> 8));
        fnv_byte(hash, static_cast<std::uint8_t>(value >> 16));
        fnv_byte(hash, static_cast<std::uint8_t>(value >> 24));
    }

    void fnv_u64(std::uint64_t& hash, std::uint64_t value)
    {
        fnv_u32(hash, static_cast<std::uint32_t>(value));
        fnv_u32(hash, static_cast<std::uint32_t>(value >> 32));
    }

    float canonical_float(float value)
    {
        if (value == 0.0f)
        {
            return 0.0f;
        }

        return value;
    }

    void fnv_f32(std::uint64_t& hash, float value)
    {
        const float canonical = canonical_float(value);
        fnv_u32(hash, std::bit_cast<std::uint32_t>(canonical));
    }

    void fnv_instance(std::uint64_t& hash, const rf::core::GpuSpriteInstance& instance)
    {
        fnv_f32(hash, instance.world_xx);
        fnv_f32(hash, instance.world_xy);
        fnv_f32(hash, instance.world_tx);
        fnv_f32(hash, instance.world_yx);
        fnv_f32(hash, instance.world_yy);
        fnv_f32(hash, instance.world_ty);
        fnv_f32(hash, instance.u0);
        fnv_f32(hash, instance.v0);
        fnv_f32(hash, instance.u1);
        fnv_f32(hash, instance.v1);
        fnv_f32(hash, instance.color_r);
        fnv_f32(hash, instance.color_g);
        fnv_f32(hash, instance.color_b);
        fnv_f32(hash, instance.color_a);
        fnv_f32(hash, instance.normal_scale);
        fnv_f32(hash, instance.pad0);
        fnv_f32(hash, instance.pad1);
        fnv_f32(hash, instance.pad2);
        fnv_f32(hash, instance.pad3);
        fnv_f32(hash, instance.pad4);
    }
} // namespace

namespace rf::core
{
    std::uint64_t CommandStream::command_hash() const
    {
        std::uint64_t hash = k_fnv_offset;
        fnv_u32(hash, stats.sprite_count);
        fnv_u32(hash, stats.batch_count);
        fnv_u32(hash, stats.clipped_lights);
        fnv_u32(hash, 2u + draw_count);
        fnv_byte(hash, static_cast<std::uint8_t>(ECommandType::Clear));
        fnv_f32(hash, clear_r);
        fnv_f32(hash, clear_g);
        fnv_f32(hash, clear_b);
        fnv_f32(hash, clear_a);
        fnv_byte(hash, static_cast<std::uint8_t>(ECommandType::SetCamera));

        for (const float value : camera.clip)
        {
            fnv_f32(hash, value);
        }

        for (std::uint32_t i = 0; i < draw_count; ++i)
        {
            const DrawSpritesCommand& draw = draws[i];
            fnv_byte(hash, static_cast<std::uint8_t>(ECommandType::DrawSprites));
            fnv_u64(hash, draw.sort_key.value);
            fnv_u32(hash, draw.pipeline.index);
            fnv_u32(hash, draw.pipeline.generation);
            fnv_u32(hash, draw.material.index);
            fnv_u32(hash, draw.material.generation);
            fnv_u32(hash, draw.first_instance);
            fnv_u32(hash, draw.instance_count);
        }

        fnv_u32(hash, instance_count);

        for (std::uint32_t i = 0; i < instance_count; ++i)
        {
            fnv_instance(hash, instances[i]);
        }

        if (tile_count > 0)
        {
            fnv_u32(hash, tile_count);
            fnv_u32(hash, tiles_x);
            fnv_u32(hash, tiles_y);

            for (std::uint32_t tile_index = 0; tile_index < tile_count; ++tile_index)
            {
                const LightTile& tile = tiles[tile_index];
                fnv_u32(hash, tile.count);

                for (std::uint32_t slot = 0; slot < k_max_lights_per_tile; ++slot)
                {
                    fnv_u32(hash, tile.indices[slot]);
                }
            }
        }

        return hash;
    }
} // namespace rf::core
