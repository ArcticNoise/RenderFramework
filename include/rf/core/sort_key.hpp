#pragma once

#include <cstdint>
#include <rf/core/EBlendMode.hpp>
#include <rf/core/EStatus.hpp>

namespace rf::core
{
    struct SortKey
    {
        std::uint64_t value;

        constexpr bool operator==(const SortKey& other) const
        {
            return value == other.value;
        }

        constexpr bool operator<(const SortKey& other) const
        {
            return value < other.value;
        }
    };

    constexpr SortKey pack_sort_key(std::uint8_t pass,
                                    std::uint8_t layer,
                                    std::uint16_t pipeline_index,
                                    std::uint16_t material_index,
                                    std::uint16_t sequence)
    {
        return SortKey{(static_cast<std::uint64_t>(pass) << 56) |
                       (static_cast<std::uint64_t>(layer) << 48) |
                       (static_cast<std::uint64_t>(pipeline_index) << 32) |
                       (static_cast<std::uint64_t>(material_index) << 16) |
                       static_cast<std::uint64_t>(sequence)};
    }

    constexpr void unpack_sort_key(const SortKey& key,
                                   std::uint8_t& pass,
                                   std::uint8_t& layer,
                                   std::uint16_t& pipeline_index,
                                   std::uint16_t& material_index,
                                   std::uint16_t& sequence)
    {
        pass = static_cast<std::uint8_t>(key.value >> 56);
        layer = static_cast<std::uint8_t>(key.value >> 48);
        pipeline_index = static_cast<std::uint16_t>(key.value >> 32);
        material_index = static_cast<std::uint16_t>(key.value >> 16);
        sequence = static_cast<std::uint16_t>(key.value);
    }

    constexpr EStatus sort_pass(EBlendMode blend, std::uint8_t& pass)
    {
        if (blend == EBlendMode::Opaque)
        {
            pass = 0;
            return EStatus::Ok;
        }

        if (blend == EBlendMode::Alpha || blend == EBlendMode::Premultiplied)
        {
            pass = 1;
            return EStatus::Ok;
        }

        return EStatus::InvalidArgument;
    }
} // namespace rf::core
