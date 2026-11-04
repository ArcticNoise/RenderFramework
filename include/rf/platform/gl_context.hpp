#pragma once

#include <rf/core/EStatus.hpp>

namespace rf::platform
{
    struct GlContextDesc;
    class Window;

    class GlContext
    {
    public:
        GlContext();
        ~GlContext();

        GlContext(const GlContext&) = delete;
        GlContext& operator=(const GlContext&) = delete;

        GlContext(GlContext&& other);
        GlContext& operator=(GlContext&& other);

        rf::core::EStatus create(Window* window, const GlContextDesc& desc);
        rf::core::EStatus make_current();
        rf::core::EStatus destroy();

    private:
        struct Native;
        Native* native_ = nullptr;

        rf::core::EStatus open_native(const GlContextDesc& desc);
        void close_native();
        rf::core::EStatus bind_native();
    };
} // namespace rf::platform
