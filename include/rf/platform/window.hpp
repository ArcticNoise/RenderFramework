#pragma once

#include <cstdint>
#include <rf/core/EStatus.hpp>

namespace rf::platform
{
    struct Event;
    struct WindowDesc;

    class Window
    {
    public:
        Window();
        ~Window();

        Window(const Window&) = delete;
        Window& operator=(const Window&) = delete;

        Window(Window&& other);
        Window& operator=(Window&& other);

        rf::core::EStatus create(const WindowDesc& desc);
        rf::core::EStatus destroy();
        rf::core::EStatus poll(Event* out, std::uint32_t capacity, std::uint32_t& count);
        rf::core::EStatus swap();

    private:
        struct Native;
        Native* native_ = nullptr;

        rf::core::EStatus open_native(const WindowDesc& desc);
        void close_native();
        rf::core::EStatus pump_native();
        rf::core::EStatus drain_native(Event* out, std::uint32_t capacity, std::uint32_t& count);
    };
} // namespace rf::platform
