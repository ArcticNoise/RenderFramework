#pragma once

#include <cstdint>

namespace rf::platform
{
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
} // namespace rf::platform
