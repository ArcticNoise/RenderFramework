#pragma once

#include <cstdint>
#include <rf/core/EBlendMode.hpp>
#include <rf/core/EStatus.hpp>
#include <rf/core/sort_key.hpp>
#include <rf/core/sprite_instance.hpp>

namespace rf::core
{
    struct SpriteKey
    {
        std::uint64_t hi;
        std::uint64_t lo;

        constexpr bool operator==(const SpriteKey& other) const
        {
            return hi == other.hi && lo == other.lo;
        }

        constexpr bool operator<(const SpriteKey& other) const
        {
            return hi < other.hi || (hi == other.hi && lo < other.lo);
        }
    };

    constexpr SpriteKey pack_sprite_key(std::uint8_t pass,
                                        std::uint8_t layer,
                                        std::uint16_t pipeline_index,
                                        std::uint32_t material_index,
                                        std::uint32_t entity_index,
                                        std::uint32_t entity_generation)
    {
        return SpriteKey{(static_cast<std::uint64_t>(pass) << 56) |
                             (static_cast<std::uint64_t>(layer) << 48) |
                             (static_cast<std::uint64_t>(pipeline_index) << 32) |
                             static_cast<std::uint64_t>(material_index),
                         (static_cast<std::uint64_t>(entity_index) << 32) |
                             static_cast<std::uint64_t>(entity_generation)};
    }

    constexpr void unpack_sprite_key(const SpriteKey& key,
                                     std::uint8_t& pass,
                                     std::uint8_t& layer,
                                     std::uint16_t& pipeline_index,
                                     std::uint32_t& material_index,
                                     std::uint32_t& entity_index,
                                     std::uint32_t& entity_generation)
    {
        pass = static_cast<std::uint8_t>(key.hi >> 56);
        layer = static_cast<std::uint8_t>(key.hi >> 48);
        pipeline_index = static_cast<std::uint16_t>(key.hi >> 32);
        material_index = static_cast<std::uint32_t>(key.hi);
        entity_index = static_cast<std::uint32_t>(key.lo >> 32);
        entity_generation = static_cast<std::uint32_t>(key.lo);
    }

    constexpr EStatus sprite_key(const SpriteInstance& sprite,
                                 EBlendMode blend,
                                 std::uint32_t pipeline_index,
                                 SpriteKey& out)
    {
        std::uint8_t pass = 0;
        const EStatus pass_status = sort_pass(blend, pass);

        if (pass_status != EStatus::Ok)
        {
            return pass_status;
        }

        if (sprite.layer > 255u)
        {
            return EStatus::InvalidArgument;
        }

        if (pipeline_index > 65535u)
        {
            return EStatus::InvalidArgument;
        }

        out = pack_sprite_key(pass,
                              static_cast<std::uint8_t>(sprite.layer),
                              static_cast<std::uint16_t>(pipeline_index),
                              sprite.material.index,
                              sprite.entity_index,
                              sprite.entity_generation);
        return EStatus::Ok;
    }
} // namespace rf::core
