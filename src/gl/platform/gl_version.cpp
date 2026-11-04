#include "gl_version.hpp"

#if defined(_WIN32)
#include "win32_lean.hpp"
#endif

// The Windows SDK header pulls windows.h and redefines APIENTRY. /W4 /WX
// rejects those warnings. The Khronos header used on other platforms does not.
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include <GL/gl.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#ifndef GL_MAJOR_VERSION
#define GL_MAJOR_VERSION 0x821B
#endif
#ifndef GL_MINOR_VERSION
#define GL_MINOR_VERSION 0x821C
#endif
#ifndef GL_CONTEXT_PROFILE_MASK
#define GL_CONTEXT_PROFILE_MASK 0x9126
#endif
#ifndef GL_CONTEXT_CORE_PROFILE_BIT
#define GL_CONTEXT_CORE_PROFILE_BIT 0x00000001
#endif

namespace rf::platform
{
    rf::core::EStatus gl_context_version_ok(int requested_major, int requested_minor)
    {
        int major = 0;
        int minor = 0;
        int profile = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
        const bool core = (profile & GL_CONTEXT_CORE_PROFILE_BIT) != 0;
        const bool high_enough =
            major > requested_major || (major == requested_major && minor >= requested_minor);

        if (!core || !high_enough)
        {
            return rf::core::EStatus::BackendFailure;
        }

        return rf::core::EStatus::Ok;
    }
} // namespace rf::platform
