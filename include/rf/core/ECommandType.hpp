#pragma once

#include <cstdint>

namespace rf::core
{
    enum class ECommandType : std::uint8_t
    {
        Clear = 1,
        SetCamera,
        DrawSprites,
    };
} // namespace rf::core
