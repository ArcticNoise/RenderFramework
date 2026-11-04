#include "generated/gl_functions.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <rf/core/EStatus.hpp>
#include <rf/platform/gl_context.hpp>
#include <rf/platform/gl_context_desc.hpp>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>
#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace
{
    enum class EGetter : std::uint8_t
    {
        All = 1,
        None,
        MissingCreateShader,
        MissingFirst,
        MissingLast,
    };

    EGetter g_getter = EGetter::All;
    std::vector<std::string> g_seen;
    char g_dummy = 0;

    // GL_VERTEX_SHADER, GL_VERSION, and GL_RENDERER. The loader header has no enums.
    constexpr rf::gl::GLenum k_vertex_shader = 0x8B31;
    constexpr rf::gl::GLenum k_version = 0x1F02;
    constexpr rf::gl::GLenum k_renderer = 0x1F01;

    bool ident_char(char value)
    {
        return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z') ||
               (value >= '0' && value <= '9') || value == '_';
    }

    bool has_identifier(const std::string& text, const char* name)
    {
        const std::string token(name);
        std::size_t pos = 0;

        while ((pos = text.find(token, pos)) != std::string::npos)
        {
            const bool left = pos == 0 || !ident_char(text[pos - 1]);
            const std::size_t end = pos + token.size();
            const bool right = end == text.size() || !ident_char(text[end]);

            if (left && right)
            {
                return true;
            }

            pos = end;
        }

        return false;
    }

    // cmd.exe treats single quotes as ordinary characters. generic_string
    // keeps the path on one separator so the quoted argument is one token.
    std::string shell_quote(const std::filesystem::path& path)
    {
        const std::string text = path.generic_string();
#if defined(_WIN32)
        return "\"" + text + "\"";
#else
        return "'" + text + "'";
#endif
    }

    bool clang_format_on_path()
    {
        const std::filesystem::path log =
            std::filesystem::temp_directory_path() / "rf-clang-format-probe.txt";
        const std::string command =
            shell_quote("clang-format") + " --version >" + shell_quote(log) + " 2>&1";
        const int status = std::system(command.c_str());
        std::error_code ignored;
        std::filesystem::remove(log, ignored);
        return status == 0;
    }

    const char* platform_command()
    {
#if defined(_WIN32)
        return "wglCreateContextAttribsARB";
#else
        return "glXCreateContextAttribsARB";
#endif
    }

    const char* other_platform_command()
    {
#if defined(_WIN32)
        return "glXCreateContextAttribsARB";
#else
        return "wglCreateContextAttribsARB";
#endif
    }

    template <typename Fn>
    void* pointer_bits(Fn function)
    {
        void* address = nullptr;
        static_assert(sizeof(function) == sizeof(address));
        std::memcpy(&address, &function, sizeof(address));
        return address;
    }

    void* test_get_proc(const char* name)
    {
        g_seen.emplace_back(name);

        if (g_getter == EGetter::None)
        {
            return nullptr;
        }

        if (g_getter == EGetter::MissingCreateShader && std::strcmp(name, "glCreateShader") == 0)
        {
            return nullptr;
        }

        if (g_getter == EGetter::MissingFirst && std::strcmp(name, "glActiveShaderProgram") == 0)
        {
            return nullptr;
        }

        if (g_getter == EGetter::MissingLast && std::strcmp(name, platform_command()) == 0)
        {
            return nullptr;
        }

        return &g_dummy;
    }

    std::string read_file(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        std::ostringstream buffer;
        buffer << input.rdbuf();
        return buffer.str();
    }

    void expect_same_bytes(const std::filesystem::path& left, const std::filesystem::path& right)
    {
        const std::string a = read_file(left);
        const std::string b = read_file(right);
        ASSERT_FALSE(a.empty()) << left;
        ASSERT_FALSE(b.empty()) << right;

        if (a != b)
        {
            ADD_FAILURE() << "bytes differ:\n" << left << "\n" << right;
        }
    }

    bool display_is_set()
    {
#if defined(_WIN32)
        return true;
#else
        const char* display = std::getenv("DISPLAY");
        return display != nullptr && display[0] != '\0';
#endif
    }

    void request_software_renderer()
    {
#if !defined(_WIN32)
        setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1);
#endif
    }

    rf::platform::GlContextDesc offscreen_desc()
    {
        rf::platform::GlContextDesc desc{};
        desc.major = 4;
        desc.minor = 1;
        desc.core_profile = true;
        desc.debug = false;
        desc.offscreen = true;
        desc.offscreen_width = 64;
        desc.offscreen_height = 64;
        return desc;
    }
} // namespace

TEST(GlLoader, null_getter_is_invalid_argument)
{
    const auto before = rf::gl::glCreateShader;
    EXPECT_EQ(rf::gl::load_functions(nullptr), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(rf::gl::glCreateShader, before);
}

TEST(GlLoader, no_current_context_is_unsupported)
{
    const auto before = rf::gl::glCreateShader;
    EXPECT_EQ(rf::gl::load_functions(), rf::core::EStatus::Unsupported);
    EXPECT_EQ(rf::gl::glCreateShader, before);
}

TEST(GlLoader, missing_entry_point_leaves_pointers_unchanged)
{
    const auto before = rf::gl::glCreateShader;
    const auto fence_before = rf::gl::glFenceSync;
    const auto draw_before = rf::gl::glDrawElementsInstanced;
    g_seen.clear();
    g_getter = EGetter::None;
    EXPECT_EQ(rf::gl::load_functions(&test_get_proc), rf::core::EStatus::Unsupported);
    EXPECT_EQ(g_seen.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(g_seen.front(), "glActiveShaderProgram");
    EXPECT_EQ(rf::gl::glCreateShader, before);
    EXPECT_EQ(rf::gl::glFenceSync, fence_before);
    EXPECT_EQ(rf::gl::glDrawElementsInstanced, draw_before);

    g_seen.clear();
    g_getter = EGetter::All;
    ASSERT_EQ(rf::gl::load_functions(&test_get_proc), rf::core::EStatus::Ok);
    EXPECT_EQ(g_seen.size(), rf::gl::k_gl_function_count);
    EXPECT_GT(rf::gl::k_gl_function_count, 400u);
    EXPECT_TRUE(std::is_sorted(g_seen.begin(), g_seen.end()));
    EXPECT_EQ(g_seen.front(), "glActiveShaderProgram");
    EXPECT_EQ(g_seen.back(), platform_command());
    EXPECT_NE(std::find(g_seen.begin(), g_seen.end(), "glCreateShader"), g_seen.end());
    EXPECT_EQ(std::find(g_seen.begin(), g_seen.end(), "glDispatchCompute"), g_seen.end());
    EXPECT_EQ(std::find(g_seen.begin(), g_seen.end(), other_platform_command()), g_seen.end());
    EXPECT_EQ(pointer_bits(rf::gl::glCreateShader), static_cast<void*>(&g_dummy));
    EXPECT_EQ(pointer_bits(rf::gl::glFenceSync), static_cast<void*>(&g_dummy));
    EXPECT_EQ(pointer_bits(rf::gl::glMapBufferRange), static_cast<void*>(&g_dummy));
    EXPECT_EQ(pointer_bits(rf::gl::glDrawElementsInstanced), static_cast<void*>(&g_dummy));
    EXPECT_EQ(pointer_bits(rf::gl::glReadPixels), static_cast<void*>(&g_dummy));
    EXPECT_EQ(pointer_bits(rf::gl::glVertexAttribLPointer), static_cast<void*>(&g_dummy));
    EXPECT_EQ(pointer_bits(rf::gl::glWaitSync), static_cast<void*>(&g_dummy));
#if defined(_WIN32)
    EXPECT_EQ(pointer_bits(rf::gl::wglCreateContextAttribsARB), static_cast<void*>(&g_dummy));
#else
    EXPECT_EQ(pointer_bits(rf::gl::glXCreateContextAttribsARB), static_cast<void*>(&g_dummy));
#endif

    const auto resolved = rf::gl::glCreateShader;
    g_seen.clear();
    g_getter = EGetter::MissingCreateShader;
    EXPECT_EQ(rf::gl::load_functions(&test_get_proc), rf::core::EStatus::Unsupported);
    EXPECT_EQ(rf::gl::glCreateShader, resolved);
    EXPECT_EQ(pointer_bits(rf::gl::glWaitSync), static_cast<void*>(&g_dummy));

    g_seen.clear();
    g_getter = EGetter::MissingLast;
    EXPECT_EQ(rf::gl::load_functions(&test_get_proc), rf::core::EStatus::Unsupported);
    EXPECT_EQ(g_seen.back(), platform_command());
    EXPECT_EQ(rf::gl::glCreateShader, resolved);
    EXPECT_EQ(pointer_bits(rf::gl::glWaitSync), static_cast<void*>(&g_dummy));
#if defined(_WIN32)
    EXPECT_EQ(pointer_bits(rf::gl::wglCreateContextAttribsARB), static_cast<void*>(&g_dummy));
#else
    EXPECT_EQ(pointer_bits(rf::gl::glXCreateContextAttribsARB), static_cast<void*>(&g_dummy));
#endif

    g_seen.clear();
    g_getter = EGetter::MissingFirst;
    EXPECT_EQ(rf::gl::load_functions(&test_get_proc), rf::core::EStatus::Unsupported);
    EXPECT_EQ(g_seen.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(rf::gl::glCreateShader, resolved);
    EXPECT_EQ(pointer_bits(rf::gl::glWaitSync), static_cast<void*>(&g_dummy));
}

TEST(GlLoader, generated_header_is_gl_41_core)
{
    const std::filesystem::path root{RF_SOURCE_DIR};
    const std::string header = read_file(root / "src" / "gl" / "generated" / "gl_functions.hpp");
    const std::string source = read_file(root / "src" / "gl" / "generated" / "gl_functions.cpp");
    ASSERT_FALSE(header.empty());
    ASSERT_FALSE(source.empty());

    const char* present[] = {
        "glCreateShader",
        "glFenceSync",
        "glDrawElementsInstanced",
        "glMapBufferRange",
        "glReadPixels",
        "glVertexAttribLPointer",
        "glXCreateContextAttribsARB",
        "wglCreateContextAttribsARB",
    };

    for (const char* name : present)
    {
        EXPECT_TRUE(has_identifier(header, name)) << name;
    }

    const char* absent[] = {
        "glBegin",
        "glBindImageTexture",
        "glBufferStorage",
        "glClearTexImage",
        "glDebugMessageCallback",
        "glDispatchCompute",
        "glMultiDrawArraysIndirect",
        "glTexStorage2D",
        "glVertex3f",
        "glVertexAttribBinding",
    };

    for (const char* name : absent)
    {
        EXPECT_FALSE(has_identifier(header, name)) << name;
        EXPECT_FALSE(has_identifier(source, name)) << name;
    }
}

TEST(GlLoader, generator_is_deterministic)
{
    if (!clang_format_on_path())
    {
        GTEST_SKIP() << "clang-format was not found on PATH";
    }

    const std::filesystem::path root{RF_SOURCE_DIR};
    const auto pid = static_cast<long long>(
#if defined(_WIN32)
        _getpid()
#else
        getpid()
#endif
    );
    const std::filesystem::path left =
        std::filesystem::temp_directory_path() / ("rf-gl-loader-a-" + std::to_string(pid));
    const std::filesystem::path right =
        std::filesystem::temp_directory_path() / ("rf-gl-loader-b-" + std::to_string(pid));
    std::filesystem::remove_all(left);
    std::filesystem::remove_all(right);
    std::filesystem::create_directories(left);
    std::filesystem::create_directories(right);

    const std::filesystem::path script = root / "tools" / "gen_gl_loader.py";
    const auto run = [&](const std::filesystem::path& out)
    {
        const std::filesystem::path log = out / "log.txt";
        const std::string command = "python3 " + shell_quote(script) + " --out " +
                                    shell_quote(out) + " >" + shell_quote(log) + " 2>&1";
        const int status = std::system(command.c_str());

        if (status != 0)
        {
            ADD_FAILURE() << command << "\n" << read_file(log);
        }

        return status;
    };

    ASSERT_EQ(run(left), 0);
    ASSERT_EQ(run(right), 0);
    expect_same_bytes(left / "gl_functions.hpp", right / "gl_functions.hpp");
    expect_same_bytes(left / "gl_functions.cpp", right / "gl_functions.cpp");
    expect_same_bytes(left / "gl_functions.hpp",
                      root / "src" / "gl" / "generated" / "gl_functions.hpp");
    expect_same_bytes(left / "gl_functions.cpp",
                      root / "src" / "gl" / "generated" / "gl_functions.cpp");

    const std::string cmake = read_file(root / "CMakeLists.txt");
    const std::string tests = read_file(root / "tests" / "CMakeLists.txt");
    EXPECT_EQ(cmake.find("gen_gl_loader"), std::string::npos);
    EXPECT_EQ(tests.find("gen_gl_loader"), std::string::npos);

    std::filesystem::remove_all(left);
    std::filesystem::remove_all(right);
}

TEST(GlLoader, resolves_glCreateShader_after_make_current)
{
    if (!display_is_set())
    {
        GTEST_SKIP() << "DISPLAY is unset";
    }

    request_software_renderer();
    rf::platform::GlContext context;
    const rf::core::EStatus created = context.create(nullptr, offscreen_desc());

    if (created == rf::core::EStatus::BackendFailure)
    {
        GTEST_SKIP() << "OpenGL 4.1 core is unavailable";
    }

    ASSERT_EQ(created, rf::core::EStatus::Ok);
    const auto before = rf::gl::glCreateShader;
    EXPECT_EQ(rf::gl::load_functions(), rf::core::EStatus::Unsupported);
    EXPECT_EQ(rf::gl::glCreateShader, before);

    ASSERT_EQ(context.make_current(), rf::core::EStatus::Ok);
    ASSERT_EQ(rf::gl::load_functions(), rf::core::EStatus::Ok);
    ASSERT_NE(rf::gl::glCreateShader, nullptr);
    EXPECT_NE(rf::gl::glFenceSync, nullptr);
    EXPECT_NE(rf::gl::glMapBufferRange, nullptr);
    EXPECT_NE(rf::gl::glDrawElementsInstanced, nullptr);
    EXPECT_NE(rf::gl::glReadPixels, nullptr);

#if !defined(_WIN32)
    EXPECT_NE(rf::gl::glXCreateContextAttribsARB, nullptr);
#endif

    const auto* version = reinterpret_cast<const char*>(rf::gl::glGetString(k_version));
    const auto* renderer = reinterpret_cast<const char*>(rf::gl::glGetString(k_renderer));
    ASSERT_NE(version, nullptr);
    ASSERT_NE(renderer, nullptr);
    std::printf("GL_VERSION=%s\nGL_RENDERER=%s\n", version, renderer);

#if !defined(_WIN32)
    const char* software = std::getenv("LIBGL_ALWAYS_SOFTWARE");

    if (software != nullptr && software[0] == '1')
    {
        EXPECT_NE(std::strstr(renderer, "llvmpipe"), nullptr) << renderer;
    }

#endif

    const rf::gl::GLuint shader = rf::gl::glCreateShader(k_vertex_shader);
    EXPECT_NE(shader, 0u);
    EXPECT_EQ(rf::gl::glGetError(), 0u);
    rf::gl::glDeleteShader(shader);
    EXPECT_EQ(rf::gl::glGetError(), 0u);

    const auto loaded = rf::gl::glCreateShader;
    ASSERT_EQ(rf::gl::load_functions(), rf::core::EStatus::Ok);
    EXPECT_EQ(rf::gl::glCreateShader, loaded);

    EXPECT_EQ(context.destroy(), rf::core::EStatus::Ok);
    EXPECT_EQ(rf::gl::load_functions(), rf::core::EStatus::Unsupported);
    EXPECT_EQ(rf::gl::glCreateShader, loaded);
}
