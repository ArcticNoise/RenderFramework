#include "gl_version.hpp"
#include "win32_lean.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <rf/platform/gl_context.hpp>
#include <rf/platform/gl_context_desc.hpp>

#ifndef WGL_DRAW_TO_WINDOW_ARB
#define WGL_DRAW_TO_WINDOW_ARB 0x2001
#endif
#ifndef WGL_SUPPORT_OPENGL_ARB
#define WGL_SUPPORT_OPENGL_ARB 0x2010
#endif
#ifndef WGL_DOUBLE_BUFFER_ARB
#define WGL_DOUBLE_BUFFER_ARB 0x2011
#endif
#ifndef WGL_PIXEL_TYPE_ARB
#define WGL_PIXEL_TYPE_ARB 0x2013
#endif
#ifndef WGL_TYPE_RGBA_ARB
#define WGL_TYPE_RGBA_ARB 0x202B
#endif
#ifndef WGL_RED_BITS_ARB
#define WGL_RED_BITS_ARB 0x2015
#endif
#ifndef WGL_GREEN_BITS_ARB
#define WGL_GREEN_BITS_ARB 0x2017
#endif
#ifndef WGL_BLUE_BITS_ARB
#define WGL_BLUE_BITS_ARB 0x2019
#endif
#ifndef WGL_ALPHA_BITS_ARB
#define WGL_ALPHA_BITS_ARB 0x201B
#endif
#ifndef WGL_DEPTH_BITS_ARB
#define WGL_DEPTH_BITS_ARB 0x2022
#endif
#ifndef WGL_CONTEXT_MAJOR_VERSION_ARB
#define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
#endif
#ifndef WGL_CONTEXT_MINOR_VERSION_ARB
#define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
#endif
#ifndef WGL_CONTEXT_FLAGS_ARB
#define WGL_CONTEXT_FLAGS_ARB 0x2094
#endif
#ifndef WGL_CONTEXT_DEBUG_BIT_ARB
#define WGL_CONTEXT_DEBUG_BIT_ARB 0x00000001
#endif
#ifndef WGL_CONTEXT_PROFILE_MASK_ARB
#define WGL_CONTEXT_PROFILE_MASK_ARB 0x9126
#endif
#ifndef WGL_CONTEXT_CORE_PROFILE_BIT_ARB
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001
#endif

namespace
{
    using CreateAttribs = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
    using ChooseFormat = BOOL(WINAPI*)(HDC, const int*, const FLOAT*, UINT, int*, UINT*);

    constexpr wchar_t k_class_name[] = L"rf.platform.GlContext";

    // wglCreateContextAttribsARB is only exported once some WGL context is current.
    LRESULT CALLBACK context_wnd_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
    {
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }

    ATOM ensure_class()
    {
        static ATOM atom = 0;

        if (atom != 0)
        {
            return atom;
        }

        WNDCLASSEXW cls{};
        cls.cbSize = static_cast<UINT>(sizeof(cls));
        cls.style = CS_OWNDC;
        cls.lpfnWndProc = &context_wnd_proc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpszClassName = k_class_name;
        atom = RegisterClassExW(&cls);
        return atom;
    }

    HWND create_hidden(std::uint32_t width, std::uint32_t height)
    {
        const ATOM atom = ensure_class();

        if (atom == 0)
        {
            return nullptr;
        }

        return CreateWindowExW(0,
                               k_class_name,
                               L"rf",
                               WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                               0,
                               0,
                               static_cast<int>(width),
                               static_cast<int>(height),
                               nullptr,
                               nullptr,
                               GetModuleHandleW(nullptr),
                               nullptr);
    }

    bool set_legacy_format(HDC dc)
    {
        PIXELFORMATDESCRIPTOR descriptor{};
        descriptor.nSize = static_cast<WORD>(sizeof(descriptor));
        descriptor.nVersion = 1;
        descriptor.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        descriptor.iPixelType = PFD_TYPE_RGBA;
        descriptor.cColorBits = 32;
        descriptor.cAlphaBits = 8;
        descriptor.cDepthBits = 24;
        descriptor.iLayerType = PFD_MAIN_PLANE;
        const int format = ChoosePixelFormat(dc, &descriptor);

        if (format == 0)
        {
            return false;
        }

        return SetPixelFormat(dc, format, &descriptor) == TRUE;
    }

    bool set_arb_format(HDC dc, ChooseFormat choose)
    {
        const int attributes[] = {
            WGL_DRAW_TO_WINDOW_ARB,
            TRUE,
            WGL_SUPPORT_OPENGL_ARB,
            TRUE,
            WGL_DOUBLE_BUFFER_ARB,
            TRUE,
            WGL_PIXEL_TYPE_ARB,
            WGL_TYPE_RGBA_ARB,
            WGL_RED_BITS_ARB,
            8,
            WGL_GREEN_BITS_ARB,
            8,
            WGL_BLUE_BITS_ARB,
            8,
            WGL_ALPHA_BITS_ARB,
            8,
            WGL_DEPTH_BITS_ARB,
            24,
            0,
        };
        int format = 0;
        UINT count = 0;
        const BOOL chosen = choose(dc, attributes, nullptr, 1, &format, &count);

        if (chosen != TRUE || count == 0 || format == 0)
        {
            return false;
        }

        PIXELFORMATDESCRIPTOR descriptor{};
        const int described =
            DescribePixelFormat(dc, format, static_cast<UINT>(sizeof(descriptor)), &descriptor);

        if (described == 0)
        {
            return false;
        }

        return SetPixelFormat(dc, format, &descriptor) == TRUE;
    }

    template <typename Function>
    Function load_wgl(const char* name)
    {
        const PROC loaded = wglGetProcAddress(name);
        Function function = nullptr;

        if (loaded == nullptr)
        {
            return nullptr;
        }

        static_assert(sizeof(function) == sizeof(loaded));
        std::memcpy(&function, &loaded, sizeof(function));
        return function;
    }

    struct Bootstrap
    {
        HWND hwnd = nullptr;
        HDC dc = nullptr;
        HGLRC context = nullptr;

        ~Bootstrap()
        {
            release();
        }

        void release()
        {
            if (context != nullptr)
            {
                if (wglGetCurrentContext() == context)
                {
                    wglMakeCurrent(nullptr, nullptr);
                }

                wglDeleteContext(context);
                context = nullptr;
            }

            if (dc != nullptr)
            {
                ReleaseDC(hwnd, dc);
                dc = nullptr;
            }

            if (hwnd != nullptr)
            {
                DestroyWindow(hwnd);
                hwnd = nullptr;
            }
        }
    };
} // namespace

namespace rf::platform
{
    struct GlContext::Native
    {
        HWND hwnd;
        HDC dc;
        HGLRC context;

        void release();
        rf::core::EStatus create_offscreen(const GlContextDesc& desc);
    };

    void GlContext::Native::release()
    {
        if (context != nullptr && wglGetCurrentContext() == context)
        {
            wglMakeCurrent(nullptr, nullptr);
        }

        if (context != nullptr)
        {
            wglDeleteContext(context);
            context = nullptr;
        }

        if (dc != nullptr)
        {
            ReleaseDC(hwnd, dc);
            dc = nullptr;
        }

        if (hwnd != nullptr)
        {
            DestroyWindow(hwnd);
            hwnd = nullptr;
        }
    }

    rf::core::EStatus GlContext::Native::create_offscreen(const GlContextDesc& desc)
    {
        Bootstrap bootstrap;
        bootstrap.hwnd = create_hidden(1, 1);

        if (bootstrap.hwnd == nullptr)
        {
            return rf::core::EStatus::BackendFailure;
        }

        bootstrap.dc = GetDC(bootstrap.hwnd);

        if (bootstrap.dc == nullptr || !set_legacy_format(bootstrap.dc))
        {
            return rf::core::EStatus::BackendFailure;
        }

        bootstrap.context = wglCreateContext(bootstrap.dc);

        if (bootstrap.context == nullptr || wglMakeCurrent(bootstrap.dc, bootstrap.context) != TRUE)
        {
            return rf::core::EStatus::BackendFailure;
        }

        const CreateAttribs create_attribs = load_wgl<CreateAttribs>("wglCreateContextAttribsARB");
        const ChooseFormat choose_format = load_wgl<ChooseFormat>("wglChoosePixelFormatARB");

        if (create_attribs == nullptr)
        {
            return rf::core::EStatus::BackendFailure;
        }

        hwnd = create_hidden(desc.offscreen_width, desc.offscreen_height);

        if (hwnd == nullptr)
        {
            return rf::core::EStatus::BackendFailure;
        }

        dc = GetDC(hwnd);

        if (dc == nullptr)
        {
            return rf::core::EStatus::BackendFailure;
        }

        const bool formatted = (choose_format != nullptr && set_arb_format(dc, choose_format)) ||
                               set_legacy_format(dc);

        if (!formatted)
        {
            return rf::core::EStatus::BackendFailure;
        }

        int attribs[9] = {};
        int used = 0;
        attribs[used++] = WGL_CONTEXT_MAJOR_VERSION_ARB;
        attribs[used++] = desc.major;
        attribs[used++] = WGL_CONTEXT_MINOR_VERSION_ARB;
        attribs[used++] = desc.minor;
        attribs[used++] = WGL_CONTEXT_PROFILE_MASK_ARB;
        attribs[used++] = WGL_CONTEXT_CORE_PROFILE_BIT_ARB;

        if (desc.debug)
        {
            attribs[used++] = WGL_CONTEXT_FLAGS_ARB;
            attribs[used++] = WGL_CONTEXT_DEBUG_BIT_ARB;
        }

        attribs[used] = 0;
        context = create_attribs(dc, nullptr, attribs);

        if (context == nullptr || wglMakeCurrent(dc, context) != TRUE)
        {
            return rf::core::EStatus::BackendFailure;
        }

        const rf::core::EStatus version = gl_context_version_ok(desc.major, desc.minor);

        if (version != rf::core::EStatus::Ok)
        {
            return version;
        }

        if (wglGetCurrentContext() == context && wglMakeCurrent(nullptr, nullptr) != TRUE)
        {
            return rf::core::EStatus::BackendFailure;
        }

        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlContext::open_native(const GlContextDesc& desc)
    {
        auto* native = static_cast<Native*>(std::malloc(sizeof(Native)));

        if (native == nullptr)
        {
            return rf::core::EStatus::OutOfMemory;
        }

        native->hwnd = nullptr;
        native->dc = nullptr;
        native->context = nullptr;
        const rf::core::EStatus status = native->create_offscreen(desc);

        if (status != rf::core::EStatus::Ok)
        {
            native->release();
            std::free(native);
            return status;
        }

        native_ = native;
        return rf::core::EStatus::Ok;
    }

    void GlContext::close_native()
    {
        if (native_ == nullptr)
        {
            return;
        }

        native_->release();
        std::free(native_);
        native_ = nullptr;
    }

    rf::core::EStatus GlContext::bind_native()
    {
        if (wglMakeCurrent(native_->dc, native_->context) != TRUE)
        {
            return rf::core::EStatus::BackendFailure;
        }

        return rf::core::EStatus::Ok;
    }
} // namespace rf::platform
