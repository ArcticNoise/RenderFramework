#pragma once

#include <cstdint>
#include <rf/platform/EEventType.hpp>
#include <rf/platform/EKey.hpp>
#include <rf/platform/EMouseButton.hpp>

namespace rf::platform
{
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
} // namespace rf::platform
