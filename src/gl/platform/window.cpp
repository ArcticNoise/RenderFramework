#include "utf8.hpp"

#include <rf/platform/window.hpp>
#include <rf/platform/window_desc.hpp>

namespace
{
    constexpr std::uint32_t k_max_extent = 65535u;

    bool extent_ok(std::uint32_t width, std::uint32_t height)
    {
        return width > 0 && height > 0 && width <= k_max_extent && height <= k_max_extent;
    }
} // namespace

namespace rf::platform
{
    Window::Window() = default;

    Window::~Window()
    {
        destroy();
    }

    Window::Window(Window&& other)
        : native_(other.native_)
    {
        other.native_ = nullptr;
    }

    Window& Window::operator=(Window&& other)
    {
        if (this != &other)
        {
            destroy();
            native_ = other.native_;
            other.native_ = nullptr;
        }

        return *this;
    }

    rf::core::EStatus Window::create(const WindowDesc& desc)
    {
        if (desc.title == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!utf8_valid(desc.title))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!extent_ok(desc.width, desc.height))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (native_ != nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        return open_native(desc);
    }

    rf::core::EStatus Window::destroy()
    {
        if (native_ == nullptr)
        {
            return rf::core::EStatus::Ok;
        }

        close_native();
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus Window::poll(Event* out, std::uint32_t capacity, std::uint32_t& count)
    {
        if (native_ == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (capacity > 0 && out == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        const rf::core::EStatus pumped = pump_native();

        if (pumped != rf::core::EStatus::Ok)
        {
            return pumped;
        }

        return drain_native(out, capacity, count);
    }

    rf::core::EStatus Window::swap()
    {
        if (native_ == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        return rf::core::EStatus::Unsupported;
    }
} // namespace rf::platform
