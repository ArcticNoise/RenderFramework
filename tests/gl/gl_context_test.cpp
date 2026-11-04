#include <gtest/gtest.h>

#if defined(_WIN32)
// SDK gl.h uses WINGDIAPI and APIENTRY from windows.h. Including it first is an error.
#include "platform/win32_lean.hpp"
#endif

// The Windows SDK header redefines APIENTRY. /W4 /WX rejects those warnings.
// The Khronos header used on other platforms does not.
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include <GL/gl.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <rf/core/EStatus.hpp>
#include <rf/platform/gl_context.hpp>
#include <rf/platform/gl_context_desc.hpp>
#include <rf/platform/window.hpp>
#include <utility>

namespace
{
    bool display_is_set()
    {
#if defined(_WIN32)
        return true;
#else
        const char* display = std::getenv("DISPLAY");
        return display != nullptr && display[0] != '\0';
#endif
    }

    void move_assign(rf::platform::GlContext& destination, rf::platform::GlContext& source)
    {
        destination = std::move(source);
    }

    void request_software_renderer()
    {
#if !defined(_WIN32)
        setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
#endif
    }

    rf::platform::GlContextDesc offscreen_desc(int major,
                                               int minor,
                                               std::uint32_t width,
                                               std::uint32_t height)
    {
        rf::platform::GlContextDesc desc{};
        desc.major = major;
        desc.minor = minor;
        desc.core_profile = true;
        desc.debug = false;
        desc.offscreen = true;
        desc.offscreen_width = width;
        desc.offscreen_height = height;
        return desc;
    }

    bool parse_gl_version(const char* text, int& major, int& minor)
    {
        if (text == nullptr || text[0] < '0' || text[0] > '9')
        {
            return false;
        }

        int parsed_major = 0;
        int index = 0;

        while (text[index] >= '0' && text[index] <= '9')
        {
            parsed_major = parsed_major * 10 + (text[index] - '0');
            ++index;
        }

        if (text[index] != '.')
        {
            return false;
        }

        ++index;

        if (text[index] < '0' || text[index] > '9')
        {
            return false;
        }

        int parsed_minor = 0;

        while (text[index] >= '0' && text[index] <= '9')
        {
            parsed_minor = parsed_minor * 10 + (text[index] - '0');
            ++index;
        }

        major = parsed_major;
        minor = parsed_minor;
        return true;
    }

    bool core_version_at_least(const char* text, int need_major, int need_minor)
    {
        int major = 0;
        int minor = 0;

        if (!parse_gl_version(text, major, minor))
        {
            return false;
        }

        if (std::strstr(text, "Core Profile") == nullptr)
        {
            return false;
        }

        return major > need_major || (major == need_major && minor >= need_minor);
    }

    bool expect_core_string(int need_major, int need_minor)
    {
        const auto* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        const auto* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));

        if (version == nullptr || renderer == nullptr)
        {
            ADD_FAILURE() << "glGetString returned null";
            return false;
        }

        std::printf("GL_VERSION=%s\nGL_RENDERER=%s\n", version, renderer);
        const bool core = core_version_at_least(version, need_major, need_minor);
        EXPECT_TRUE(core) << version;

        if (!core)
        {
            return false;
        }

#if !defined(_WIN32)
        const char* software = std::getenv("LIBGL_ALWAYS_SOFTWARE");

        if (software != nullptr && software[0] == '1')
        {
            const bool llvmpipe = std::strstr(renderer, "llvmpipe") != nullptr;
            EXPECT_TRUE(llvmpipe) << renderer;
            return llvmpipe;
        }

#endif

        return true;
    }
} // namespace

TEST(GlContext, missing_display_is_backend_failure)
{
    if (display_is_set())
    {
        GTEST_SKIP() << "DISPLAY is set";
    }

    rf::platform::GlContext context;
    EXPECT_EQ(context.create(nullptr, offscreen_desc(4, 1, 64, 64)),
              rf::core::EStatus::BackendFailure);
    EXPECT_EQ(context.make_current(), rf::core::EStatus::Unsupported);
    EXPECT_EQ(context.destroy(), rf::core::EStatus::Ok);
    EXPECT_EQ(context.destroy(), rf::core::EStatus::Ok);

    rf::platform::Window window;
    EXPECT_EQ(context.create(&window, offscreen_desc(4, 1, 1, 1)),
              rf::core::EStatus::BackendFailure);
    EXPECT_EQ(context.make_current(), rf::core::EStatus::Unsupported);
}

TEST(GlContext, offscreen_pbuffer_is_core_41)
{
    if (!display_is_set())
    {
        GTEST_SKIP() << "DISPLAY is unset";
    }

    request_software_renderer();
    rf::platform::GlContext context;
    rf::platform::Window ignored;
    const rf::core::EStatus created = context.create(&ignored, offscreen_desc(4, 1, 64, 64));

    if (created == rf::core::EStatus::BackendFailure)
    {
        GTEST_SKIP() << "OpenGL 4.1 core is unavailable";
    }

    ASSERT_EQ(created, rf::core::EStatus::Ok);
    EXPECT_EQ(context.create(nullptr, offscreen_desc(3, 3, 64, 64)),
              rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(context.make_current(), rf::core::EStatus::Ok);
    ASSERT_TRUE(expect_core_string(4, 1));
    EXPECT_EQ(context.make_current(), rf::core::EStatus::Ok);
    ASSERT_TRUE(expect_core_string(4, 1));
    EXPECT_EQ(context.destroy(), rf::core::EStatus::Ok);
    EXPECT_EQ(context.make_current(), rf::core::EStatus::Unsupported);
    EXPECT_EQ(context.destroy(), rf::core::EStatus::Ok);
}

TEST(GlContext, one_pixel_debug_and_higher_minor)
{
    if (!display_is_set())
    {
        GTEST_SKIP() << "DISPLAY is unset";
    }

    request_software_renderer();
    rf::platform::GlContext tiny;
    const rf::core::EStatus tiny_status = tiny.create(nullptr, offscreen_desc(4, 1, 1, 1));

    if (tiny_status == rf::core::EStatus::BackendFailure)
    {
        GTEST_SKIP() << "OpenGL 4.1 core is unavailable";
    }

    ASSERT_EQ(tiny_status, rf::core::EStatus::Ok);
    ASSERT_EQ(tiny.make_current(), rf::core::EStatus::Ok);
    ASSERT_TRUE(expect_core_string(4, 1));
    EXPECT_EQ(tiny.destroy(), rf::core::EStatus::Ok);

    rf::platform::GlContextDesc debug_desc = offscreen_desc(4, 1, 64, 64);
    debug_desc.debug = true;
    rf::platform::GlContext debug_context;
    const rf::core::EStatus debug_status = debug_context.create(nullptr, debug_desc);
    ASSERT_EQ(debug_status, rf::core::EStatus::Ok);
    ASSERT_EQ(debug_context.make_current(), rf::core::EStatus::Ok);
    ASSERT_TRUE(expect_core_string(4, 1));
    EXPECT_EQ(debug_context.destroy(), rf::core::EStatus::Ok);

    rf::platform::GlContext higher;
    const rf::core::EStatus higher_status = higher.create(nullptr, offscreen_desc(4, 5, 64, 64));
    EXPECT_NE(higher_status, rf::core::EStatus::Unsupported);
    EXPECT_NE(higher_status, rf::core::EStatus::InvalidArgument);

    if (higher_status == rf::core::EStatus::BackendFailure)
    {
        GTEST_SKIP() << "OpenGL 4.5 core is unavailable";
    }

    ASSERT_EQ(higher_status, rf::core::EStatus::Ok);
    ASSERT_EQ(higher.make_current(), rf::core::EStatus::Ok);
    ASSERT_TRUE(expect_core_string(4, 5));
    EXPECT_EQ(higher.destroy(), rf::core::EStatus::Ok);
}

TEST(GlContext, many_contexts_move_and_reopen)
{
    if (!display_is_set())
    {
        GTEST_SKIP() << "DISPLAY is unset";
    }

    request_software_renderer();
    constexpr int k_many = 4;
    rf::platform::GlContext contexts[k_many];

    for (int index = 0; index < k_many; ++index)
    {
        const auto width = static_cast<std::uint32_t>(16 + index);
        const rf::core::EStatus status =
            contexts[index].create(nullptr, offscreen_desc(4, 1, width, 8));

        if (status == rf::core::EStatus::BackendFailure)
        {
            GTEST_SKIP() << "OpenGL 4.1 core is unavailable";
        }

        ASSERT_EQ(status, rf::core::EStatus::Ok);
    }

    for (int index = 0; index < k_many; ++index)
    {
        ASSERT_EQ(contexts[index].make_current(), rf::core::EStatus::Ok);
        ASSERT_TRUE(expect_core_string(4, 1));
    }

    rf::platform::GlContext taken(std::move(contexts[0]));
    EXPECT_EQ(contexts[0].make_current(), rf::core::EStatus::Unsupported);
    EXPECT_EQ(contexts[0].destroy(), rf::core::EStatus::Ok);
    ASSERT_EQ(taken.make_current(), rf::core::EStatus::Ok);
    ASSERT_TRUE(expect_core_string(4, 1));

    rf::platform::GlContext assigned;
    ASSERT_EQ(assigned.create(nullptr, offscreen_desc(4, 1, 8, 8)), rf::core::EStatus::Ok);
    assigned = std::move(taken);
    EXPECT_EQ(taken.make_current(), rf::core::EStatus::Unsupported);
    EXPECT_EQ(taken.destroy(), rf::core::EStatus::Ok);
    ASSERT_EQ(assigned.make_current(), rf::core::EStatus::Ok);
    ASSERT_TRUE(expect_core_string(4, 1));
    move_assign(assigned, assigned);
    ASSERT_EQ(assigned.make_current(), rf::core::EStatus::Ok);

    EXPECT_EQ(assigned.destroy(), rf::core::EStatus::Ok);
    ASSERT_EQ(assigned.create(nullptr, offscreen_desc(4, 1, 64, 64)), rf::core::EStatus::Ok);
    ASSERT_EQ(assigned.make_current(), rf::core::EStatus::Ok);
    ASSERT_TRUE(expect_core_string(4, 1));

    for (int index = 1; index < k_many; ++index)
    {
        EXPECT_EQ(contexts[index].destroy(), rf::core::EStatus::Ok);
    }
}

TEST(GlContext, max_extent_is_not_invalid_argument)
{
    if (!display_is_set())
    {
        GTEST_SKIP() << "DISPLAY is unset";
    }

    request_software_renderer();
    rf::platform::GlContext context;
    const rf::core::EStatus status = context.create(nullptr, offscreen_desc(4, 1, 65535, 1));
    EXPECT_NE(status, rf::core::EStatus::InvalidArgument);
    EXPECT_NE(status, rf::core::EStatus::Unsupported);
    EXPECT_TRUE(status == rf::core::EStatus::Ok || status == rf::core::EStatus::BackendFailure);

    if (status == rf::core::EStatus::Ok)
    {
        EXPECT_EQ(context.make_current(), rf::core::EStatus::Ok);
        EXPECT_EQ(context.destroy(), rf::core::EStatus::Ok);
    }
    else
    {
        EXPECT_EQ(context.make_current(), rf::core::EStatus::Unsupported);
        EXPECT_EQ(context.destroy(), rf::core::EStatus::Ok);
    }
}
