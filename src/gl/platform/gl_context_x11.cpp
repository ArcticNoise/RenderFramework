#include "gl_version.hpp"
#include "x11_error.hpp"

#include <GL/glx.h>
#include <GL/glxext.h>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <rf/platform/gl_context.hpp>
#include <rf/platform/gl_context_desc.hpp>

namespace
{
    bool extension_listed(const char* list, const char* name)
    {
        if (list == nullptr || name == nullptr)
        {
            return false;
        }

        const std::size_t name_length = std::strlen(name);
        const char* cursor = list;

        while (*cursor != '\0')
        {
            while (*cursor == ' ')
            {
                ++cursor;
            }

            const char* const start = cursor;

            while (*cursor != '\0' && *cursor != ' ')
            {
                ++cursor;
            }

            const auto token_length = static_cast<std::size_t>(cursor - start);

            if (token_length == name_length && std::memcmp(start, name, name_length) == 0)
            {
                return true;
            }
        }

        return false;
    }

    bool x_failed(Display* display)
    {
        XSync(display, False);
        return rf::platform::x11_error_code() != 0;
    }

    PFNGLXCREATECONTEXTATTRIBSARBPROC load_create_attribs()
    {
        const __GLXextFuncPtr loaded =
            glXGetProcAddressARB(reinterpret_cast<const GLubyte*>("glXCreateContextAttribsARB"));
        PFNGLXCREATECONTEXTATTRIBSARBPROC function = nullptr;

        if (loaded == nullptr)
        {
            return nullptr;
        }

        static_assert(sizeof(function) == sizeof(loaded));
        std::memcpy(&function, &loaded, sizeof(function));
        return function;
    }
} // namespace

namespace rf::platform
{
    struct GlContext::Native
    {
        Display* display;
        GLXPbuffer pbuffer;
        GLXContext context;

        void release();
        rf::core::EStatus create_offscreen(const GlContextDesc& desc);
    };

    void GlContext::Native::release()
    {
        if (display == nullptr)
        {
            return;
        }

        if (glXGetCurrentDisplay() == display)
        {
            glXMakeCurrent(display, None, nullptr);
        }

        if (context != nullptr)
        {
            glXDestroyContext(display, context);
            context = nullptr;
        }

        if (pbuffer != 0)
        {
            glXDestroyPbuffer(display, pbuffer);
            pbuffer = 0;
        }

        // Close only after the server has dropped the context. Otherwise the next
        // XOpenDisplay in this process can fail.
        XSync(display, False);
        XCloseDisplay(display);
        display = nullptr;
    }

    rf::core::EStatus GlContext::Native::create_offscreen(const GlContextDesc& desc)
    {
        const int screen = DefaultScreen(display);
        int glx_major = 0;
        int glx_minor = 0;
        x11_clear_error();

        if (glXQueryVersion(display, &glx_major, &glx_minor) != True || glx_major < 1 ||
            (glx_major == 1 && glx_minor < 3) || x_failed(display))
        {
            return rf::core::EStatus::BackendFailure;
        }

        const char* const extensions = glXQueryExtensionsString(display, screen);
        const bool create_context = extension_listed(extensions, "GLX_ARB_create_context");
        const bool core_profile = extension_listed(extensions, "GLX_ARB_create_context_profile");

        if (!create_context || !core_profile)
        {
            return rf::core::EStatus::BackendFailure;
        }

        const PFNGLXCREATECONTEXTATTRIBSARBPROC create_attribs = load_create_attribs();

        if (create_attribs == nullptr)
        {
            return rf::core::EStatus::BackendFailure;
        }

        const int attributes[] = {
            GLX_DRAWABLE_TYPE,
            GLX_PBUFFER_BIT,
            GLX_RENDER_TYPE,
            GLX_RGBA_BIT,
            GLX_RED_SIZE,
            8,
            GLX_GREEN_SIZE,
            8,
            GLX_BLUE_SIZE,
            8,
            GLX_ALPHA_SIZE,
            8,
            None,
        };
        int count = 0;
        x11_clear_error();
        GLXFBConfig* const configs = glXChooseFBConfig(display, screen, attributes, &count);

        if (configs == nullptr || count <= 0 || x_failed(display))
        {
            if (configs != nullptr)
            {
                XFree(configs);
            }

            return rf::core::EStatus::BackendFailure;
        }

        GLXFBConfig chosen = nullptr;
        bool found = false;
        const int width = static_cast<int>(desc.offscreen_width);
        const int height = static_cast<int>(desc.offscreen_height);

        for (int index = 0; index < count; ++index)
        {
            int max_width = 0;
            int max_height = 0;
            glXGetFBConfigAttrib(display, configs[index], GLX_MAX_PBUFFER_WIDTH, &max_width);
            glXGetFBConfigAttrib(display, configs[index], GLX_MAX_PBUFFER_HEIGHT, &max_height);

            if (max_width >= width && max_height >= height)
            {
                chosen = configs[index];
                found = true;
                break;
            }
        }

        XFree(configs);

        if (!found || x_failed(display))
        {
            return rf::core::EStatus::BackendFailure;
        }

        const int pbuffer_attributes[] = {
            GLX_PBUFFER_WIDTH,
            width,
            GLX_PBUFFER_HEIGHT,
            height,
            None,
        };
        x11_clear_error();
        pbuffer = glXCreatePbuffer(display, chosen, pbuffer_attributes);

        if (pbuffer == 0 || x_failed(display))
        {
            return rf::core::EStatus::BackendFailure;
        }

        int attribs[9] = {};
        int used = 0;
        attribs[used++] = GLX_CONTEXT_MAJOR_VERSION_ARB;
        attribs[used++] = desc.major;
        attribs[used++] = GLX_CONTEXT_MINOR_VERSION_ARB;
        attribs[used++] = desc.minor;
        attribs[used++] = GLX_CONTEXT_PROFILE_MASK_ARB;
        attribs[used++] = GLX_CONTEXT_CORE_PROFILE_BIT_ARB;

        if (desc.debug)
        {
            attribs[used++] = GLX_CONTEXT_FLAGS_ARB;
            attribs[used++] = GLX_CONTEXT_DEBUG_BIT_ARB;
        }

        attribs[used] = None;
        x11_clear_error();
        context = create_attribs(display, chosen, nullptr, True, attribs);

        if (context == nullptr || x_failed(display))
        {
            return rf::core::EStatus::BackendFailure;
        }

        x11_clear_error();
        const Bool made = glXMakeCurrent(display, pbuffer, context);

        if (made != True || x_failed(display))
        {
            return rf::core::EStatus::BackendFailure;
        }

        const rf::core::EStatus version = gl_context_version_ok(desc.major, desc.minor);

        if (version != rf::core::EStatus::Ok)
        {
            return version;
        }

        if (glXGetCurrentContext() == context)
        {
            x11_clear_error();
            const Bool unbound = glXMakeCurrent(display, None, nullptr);

            if (unbound != True || x_failed(display))
            {
                return rf::core::EStatus::BackendFailure;
            }
        }

        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlContext::open_native(const GlContextDesc& desc)
    {
        Display* const display = x11_open_display();

        if (display == nullptr)
        {
            return rf::core::EStatus::BackendFailure;
        }

        XSync(display, False);
        x11_clear_error();
        auto* native = static_cast<Native*>(std::malloc(sizeof(Native)));

        if (native == nullptr)
        {
            XCloseDisplay(display);
            return rf::core::EStatus::OutOfMemory;
        }

        native->display = display;
        native->pbuffer = 0;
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
        x11_clear_error();
        const Bool made = glXMakeCurrent(native_->display, native_->pbuffer, native_->context);

        if (made != True || x_failed(native_->display))
        {
            return rf::core::EStatus::BackendFailure;
        }

        return rf::core::EStatus::Ok;
    }
} // namespace rf::platform
