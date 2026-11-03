#pragma once

#include <cstdint>

namespace rf::core
{
    enum class EBlendMode : std::uint8_t
    {
        Opaque = 1,
        Alpha,
        Premultiplied,
    };
} // namespace rf::core
