#include <cstdint>
#include <rf/platform/gl_context.hpp>
#include <rf/platform/gl_context_desc.hpp>

namespace
{
    constexpr std::uint32_t k_max_extent = 65535u;

    bool version_ok(const rf::platform::GlContextDesc& desc)
    {
        return desc.major == 4 && desc.minor >= 1;
    }

    bool offscreen_extent_ok(const rf::platform::GlContextDesc& desc)
    {
        return desc.offscreen_width > 0 && desc.offscreen_height > 0 &&
               desc.offscreen_width <= k_max_extent && desc.offscreen_height <= k_max_extent;
    }
} // namespace

namespace rf::platform
{
    GlContext::GlContext() = default;

    GlContext::~GlContext()
    {
        destroy();
    }

    GlContext::GlContext(GlContext&& other)
        : native_(other.native_)
    {
        other.native_ = nullptr;
    }

    GlContext& GlContext::operator=(GlContext&& other)
    {
        if (this != &other)
        {
            destroy();
            native_ = other.native_;
            other.native_ = nullptr;
        }

        return *this;
    }

    rf::core::EStatus GlContext::create(Window* window, const GlContextDesc& desc)
    {
        if (native_ != nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!version_ok(desc))
        {
            return rf::core::EStatus::Unsupported;
        }

        if (!desc.core_profile)
        {
            return rf::core::EStatus::Unsupported;
        }

        if (!desc.offscreen && window == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (desc.offscreen && !offscreen_extent_ok(desc))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!desc.offscreen)
        {
            return rf::core::EStatus::Unsupported;
        }

        return open_native(desc);
    }

    rf::core::EStatus GlContext::make_current()
    {
        if (native_ == nullptr)
        {
            return rf::core::EStatus::Unsupported;
        }

        return bind_native();
    }

    rf::core::EStatus GlContext::destroy()
    {
        if (native_ == nullptr)
        {
            return rf::core::EStatus::Ok;
        }

        close_native();
        return rf::core::EStatus::Ok;
    }
} // namespace rf::platform
