#include "generated/gl_functions.hpp"

#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <rf/core/EBlendMode.hpp>
#include <rf/core/ELightType.hpp>
#include <rf/core/EStatus.hpp>
#include <rf/core/ETextureFormat.hpp>
#include <rf/core/build_commands.hpp>
#include <rf/core/build_desc.hpp>
#include <rf/core/camera.hpp>
#include <rf/core/camera_matrices.hpp>
#include <rf/core/command_stream.hpp>
#include <rf/core/draw_sprites_command.hpp>
#include <rf/core/gpu_sprite_instance.hpp>
#include <rf/core/light.hpp>
#include <rf/core/light_tile.hpp>
#include <rf/core/material_desc.hpp>
#include <rf/core/pipeline_desc.hpp>
#include <rf/core/render_scene.hpp>
#include <rf/core/sprite_batch_key.hpp>
#include <rf/core/sprite_color.hpp>
#include <rf/core/sprite_instance.hpp>
#include <rf/core/sprite_position.hpp>
#include <rf/core/sprite_rotation.hpp>
#include <rf/core/sprite_size.hpp>
#include <rf/core/sprite_uv.hpp>
#include <rf/core/texture_desc.hpp>
#include <rf/core/texture_upload.hpp>
#include <rf/gl/gl_device.hpp>
#include <rf/gl/gl_device_desc.hpp>
#include <rf/platform/gl_context.hpp>
#include <rf/platform/gl_context_desc.hpp>
#include <type_traits>
#include <vector>

namespace
{
    constexpr rf::gl::GLenum k_color_buffer_bit = 0x00004000;
    constexpr rf::gl::GLenum k_rgba = 0x1908;
    constexpr rf::gl::GLenum k_unsigned_byte = 0x1401;
    constexpr rf::gl::GLenum k_pack_alignment = 0x0D05;
    constexpr rf::gl::GLenum k_framebuffer = 0x8D40;
    constexpr rf::gl::GLenum k_color_attachment0 = 0x8CE0;
    constexpr rf::gl::GLenum k_framebuffer_complete = 0x8CD5;
    constexpr rf::gl::GLenum k_texture_2d = 0x0DE1;
    constexpr rf::gl::GLenum k_rgba8 = 0x8058;
    constexpr rf::gl::GLenum k_texture_min_filter = 0x2801;
    constexpr rf::gl::GLenum k_texture_mag_filter = 0x2800;
    constexpr rf::gl::GLenum k_nearest = 0x2600;
    constexpr rf::gl::GLenum k_renderer = 0x1F01;
    constexpr char k_center_path[] = RF_SOURCE_DIR "/tests/gl/golden/sprite_1x1.rgba";
    constexpr char k_y_up_path[] = RF_SOURCE_DIR "/tests/gl/golden/sprite_4x4.rgba";

    static_assert(std::is_trivially_copyable_v<rf::core::Light>);
    static_assert(std::is_trivially_destructible_v<rf::core::Light>);
    static_assert(static_cast<std::uint8_t>(rf::core::ELightType::Ambient) == 1);
    static_assert(static_cast<std::uint8_t>(rf::core::ELightType::Directional) == 2);
    static_assert(static_cast<std::uint8_t>(rf::core::ELightType::Point) == 3);
    static_assert(static_cast<std::uint8_t>(rf::core::ELightType::Spot) == 4);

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

    struct Vec3
    {
        float x;
        float y;
        float z;
    };

    Vec3 vec3(float x, float y, float z)
    {
        return Vec3{x, y, z};
    }

    float dot3(Vec3 a, Vec3 b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    Vec3 normalize3(Vec3 value)
    {
        const float length = std::sqrt(dot3(value, value));
        return vec3(value.x / length, value.y / length, value.z / length);
    }

    float decode_axis(std::uint8_t byte)
    {
        return static_cast<float>(byte) / 255.0f * 2.0f - 1.0f;
    }

    float encode_srgb(float value)
    {
        if (!(value > 0.0f))
        {
            return 0.0f;
        }

        if (value >= 1.0f)
        {
            return 1.0f;
        }

        if (value <= 0.0031308f)
        {
            return value * 12.92f;
        }

        return 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
    }

    std::uint8_t unorm8(float value)
    {
        if (!(value > 0.0f))
        {
            return 0;
        }

        if (value >= 1.0f)
        {
            return 255;
        }

        const float scaled = value * 255.0f;
        const int truncated = static_cast<int>(scaled);
        const float fraction = scaled - static_cast<float>(truncated);

        if (fraction > 0.5f)
        {
            return static_cast<std::uint8_t>(truncated + 1);
        }

        if (fraction < 0.5f)
        {
            return static_cast<std::uint8_t>(truncated);
        }

        if ((truncated & 1) == 0)
        {
            return static_cast<std::uint8_t>(truncated);
        }

        return static_cast<std::uint8_t>(truncated + 1);
    }

    std::uint8_t store_channel(float linear)
    {
        return unorm8(encode_srgb(linear));
    }

    Vec3 facing_normal()
    {
        const Vec3 sampled = vec3(decode_axis(128), decode_axis(255), decode_axis(128));
        return normalize3(sampled);
    }

    std::uint8_t directional_red()
    {
        const Vec3 normal = facing_normal();
        const float lambert = normal.y > 0.0f ? normal.y : 0.0f;
        return store_channel(lambert);
    }

    bool load_golden(const char* path,
                     std::uint32_t& width,
                     std::uint32_t& height,
                     std::vector<std::uint8_t>& pixels)
    {
        std::ifstream in(path);

        if (!in)
        {
            return false;
        }

        if (!(in >> width >> height) || width == 0 || height == 0)
        {
            return false;
        }

        const std::uint64_t texels =
            static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);

        if (texels > 256)
        {
            return false;
        }

        pixels.resize(static_cast<std::size_t>(texels * 4));

        for (std::size_t index = 0; index < pixels.size(); ++index)
        {
            int value = -1;

            if (!(in >> value) || value < 0 || value > 255)
            {
                return false;
            }

            pixels[index] = static_cast<std::uint8_t>(value);
        }

        int extra = 0;
        return !(in >> extra);
    }

    // The shader's sqrt, normalize, and sRGB pow are fp32. A GPU may disagree
    // with std::pow by a couple of unorm8 levels after the final round.
    constexpr int k_shade_tolerance = 3;

    void expect_channel(std::uint8_t got, int want, int tolerance)
    {
        const int delta = static_cast<int>(got) > want ? static_cast<int>(got) - want
                                                       : want - static_cast<int>(got);
        EXPECT_LE(delta, tolerance) << static_cast<int>(got) << " vs " << want;
    }

    void expect_shade(const std::vector<std::uint8_t>& pixels,
                      std::size_t offset,
                      int red,
                      int green,
                      int blue)
    {
        ASSERT_LT(offset + 3, pixels.size());
        expect_channel(pixels[offset], red, k_shade_tolerance);
        expect_channel(pixels[offset + 1], green, k_shade_tolerance);
        expect_channel(pixels[offset + 2], blue, k_shade_tolerance);
        expect_channel(pixels[offset + 3], 255, 0);
    }

    rf::gl::GlDeviceDesc cpu_desc(std::uint32_t instance_capacity)
    {
        rf::gl::GlDeviceDesc desc{};
        desc.frames_in_flight = 1;
        desc.instance_capacity = instance_capacity;
        desc.texture_capacity = 0;
        desc.buffer_capacity = 0;
        desc.pipeline_capacity = 0;
        return desc;
    }

    struct CpuDraw
    {
        rf::core::GpuSpriteInstance instance{};
        rf::core::DrawSpritesCommand draw{};
        rf::core::MaterialDesc material{};
        rf::core::CommandStream stream{};
        rf::gl::GlDevice device{};

        CpuDraw()
        {
            instance.world_xx = 2.0f;
            instance.world_yy = 2.0f;
            instance.u1 = 1.0f;
            instance.v1 = 1.0f;
            instance.color_r = 1.0f;
            instance.color_g = 1.0f;
            instance.color_b = 1.0f;
            instance.color_a = 1.0f;
            material.normal = rf::core::TextureHandle{0, 1};
            material.blend = rf::core::EBlendMode::Opaque;
            draw.material = rf::core::MaterialHandle{0, 1};
            draw.pipeline = rf::core::PipelineHandle{0, 1};
            draw.instance_count = 1;
            stream.draws = &draw;
            stream.draw_count = 1;
            stream.draw_capacity = 1;
            stream.instances = &instance;
            stream.instance_count = 1;
            stream.instance_capacity = 1;
            stream.viewport_width = 1;
            stream.viewport_height = 1;
            stream.camera.clip[15] = 1.0f;
            stream.materials = &material;
            stream.material_count = 1;
        }

        rf::core::EStatus submit()
        {
            return device.submit(stream);
        }
    };

    rf::core::Light directional_light(float red, float green, float blue, float intensity)
    {
        rf::core::Light light{};
        light.type = rf::core::ELightType::Directional;
        light.direction_y = -1.0f;
        light.color_r = red;
        light.color_g = green;
        light.color_b = blue;
        light.intensity = intensity;
        return light;
    }

    void fill_finite_edges(rf::core::GpuSpriteInstance& instance)
    {
        instance = {};
        instance.world_xx = 0.0f;
        instance.world_xy = std::bit_cast<float>(std::uint32_t{0x80000000u});
        instance.world_tx = std::numeric_limits<float>::denorm_min();
        instance.world_yx = -std::numeric_limits<float>::denorm_min();
        instance.world_yy = std::numeric_limits<float>::max();
        instance.world_ty = 1.0f;
        instance.u0 = 0.0f;
        instance.v0 = 0.0f;
        instance.u1 = 1.0f;
        instance.v1 = 1.0f;
        instance.color_r = 1.0f;
        instance.color_g = 1.0f;
        instance.color_b = 1.0f;
        instance.color_a = std::numeric_limits<float>::max();
    }

    void fill_sprite(rf::core::GpuSpriteInstance& instance, float yy, float ty)
    {
        instance = {};
        instance.world_xx = 2.0f;
        instance.world_yy = yy;
        instance.world_ty = ty;
        instance.u1 = 1.0f;
        instance.v1 = 1.0f;
        instance.color_r = 1.0f;
        instance.color_g = 1.0f;
        instance.color_b = 1.0f;
        instance.color_a = 1.0f;
    }

    struct ColorTarget
    {
        rf::gl::GLuint fbo = 0;
        rf::gl::GLuint texture = 0;

        bool bind(std::uint32_t width, std::uint32_t height)
        {
            rf::gl::glGenTextures(1, &texture);
            rf::gl::glBindTexture(k_texture_2d, texture);
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_min_filter,
                                    static_cast<rf::gl::GLint>(k_nearest));
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_mag_filter,
                                    static_cast<rf::gl::GLint>(k_nearest));
            rf::gl::glTexImage2D(k_texture_2d,
                                 0,
                                 static_cast<rf::gl::GLint>(k_rgba8),
                                 static_cast<rf::gl::GLsizei>(width),
                                 static_cast<rf::gl::GLsizei>(height),
                                 0,
                                 k_rgba,
                                 k_unsigned_byte,
                                 nullptr);
            rf::gl::glGenFramebuffers(1, &fbo);
            rf::gl::glBindFramebuffer(k_framebuffer, fbo);
            rf::gl::glFramebufferTexture2D(k_framebuffer,
                                           k_color_attachment0,
                                           k_texture_2d,
                                           texture,
                                           0);
            const bool complete =
                rf::gl::glCheckFramebufferStatus(k_framebuffer) == k_framebuffer_complete;
            return complete && rf::gl::glGetError() == 0;
        }

        ~ColorTarget()
        {
            if (rf::gl::glBindFramebuffer != nullptr)
            {
                rf::gl::glBindFramebuffer(k_framebuffer, 0);
            }

            if (fbo != 0 && rf::gl::glDeleteFramebuffers != nullptr)
            {
                rf::gl::glDeleteFramebuffers(1, &fbo);
            }

            if (texture != 0 && rf::gl::glDeleteTextures != nullptr)
            {
                rf::gl::glDeleteTextures(1, &texture);
            }

            if (rf::gl::glGetError == nullptr)
            {
                return;
            }

            while (rf::gl::glGetError() != 0)
            {
            }
        }

        ColorTarget() = default;
        ColorTarget(const ColorTarget&) = delete;
        ColorTarget& operator=(const ColorTarget&) = delete;
    };

#if !defined(_WIN32)
    bool renderer_is_llvmpipe()
    {
        const auto* renderer = reinterpret_cast<const char*>(rf::gl::glGetString(k_renderer));
        return renderer != nullptr && std::strstr(renderer, "llvmpipe") != nullptr;
    }
#endif

#if defined(_WIN32)
#define RF_GL_TEST_API __stdcall
#else
#define RF_GL_TEST_API
#endif

    int g_ring_draws = 0;
    int g_ring_fences = 0;
    int g_ring_buffers = 0;
    rf::gl::PFNGLDRAWARRAYSINSTANCEDPROC g_ring_draw = nullptr;
    rf::gl::PFNGLFENCESYNCPROC g_ring_fence = nullptr;
    rf::gl::PFNGLGENBUFFERSPROC g_ring_gen = nullptr;

    void RF_GL_TEST_API ring_draw(rf::gl::GLenum mode,
                                  rf::gl::GLint first,
                                  rf::gl::GLsizei count,
                                  rf::gl::GLsizei instance_count)
    {
        ++g_ring_draws;
        g_ring_draw(mode, first, count, instance_count);
    }

    rf::gl::GLsync RF_GL_TEST_API ring_fence(rf::gl::GLenum condition, rf::gl::GLbitfield flags)
    {
        ++g_ring_fences;
        return g_ring_fence(condition, flags);
    }

    void RF_GL_TEST_API ring_gen(rf::gl::GLsizei n, rf::gl::GLuint* buffers)
    {
        ++g_ring_buffers;
        g_ring_gen(n, buffers);
    }

    struct RingProbe
    {
        RingProbe()
        {
            g_ring_draws = 0;
            g_ring_fences = 0;
            g_ring_buffers = 0;
            g_ring_draw = rf::gl::glDrawArraysInstanced;
            g_ring_fence = rf::gl::glFenceSync;
            g_ring_gen = rf::gl::glGenBuffers;
            rf::gl::glDrawArraysInstanced = &ring_draw;
            rf::gl::glFenceSync = &ring_fence;
            rf::gl::glGenBuffers = &ring_gen;
        }

        ~RingProbe()
        {
            rf::gl::glDrawArraysInstanced = g_ring_draw;
            rf::gl::glFenceSync = g_ring_fence;
            rf::gl::glGenBuffers = g_ring_gen;
        }

        RingProbe(const RingProbe&) = delete;
        RingProbe& operator=(const RingProbe&) = delete;
    };

#undef RF_GL_TEST_API
} // namespace

TEST(SpriteSubmit, light_type_and_stream_fields_are_not_hashed)
{
    rf::core::RenderScene scene{};
    scene.camera.half_extent_y = 1.0f;
    scene.camera.aspect = 1.0f;
    scene.camera.viewport_x = 4;
    scene.camera.viewport_y = 5;
    scene.camera.viewport_width = 6;
    scene.camera.viewport_height = 7;
    rf::core::Light light{};
    light.type = rf::core::ELightType::Directional;
    rf::core::MaterialDesc material{};
    rf::core::CommandStream stream{};
    stream.materials = &material;
    stream.material_count = 9;
    rf::core::BuildDesc desc{};
    desc.thread_count = 1;
    ASSERT_EQ(rf::core::build_commands(scene, desc, stream), rf::core::EStatus::Ok);
    EXPECT_EQ(stream.viewport_x, 4u);
    EXPECT_EQ(stream.viewport_y, 5u);
    EXPECT_EQ(stream.viewport_width, 6u);
    EXPECT_EQ(stream.viewport_height, 7u);
    EXPECT_EQ(stream.materials, &material);
    EXPECT_EQ(stream.material_count, 9u);
    EXPECT_EQ(stream.lights, nullptr);
    EXPECT_EQ(stream.light_count, 0u);
    EXPECT_EQ(stream.tile_count, 0u);
    const std::uint64_t hash = stream.command_hash();
    stream.viewport_width = 1;
    stream.light_count = 2;
    stream.lights = &light;
    stream.tiles_x = 3;
    EXPECT_EQ(stream.command_hash(), hash);
}

TEST(SpriteSubmit, clear_does_not_read_a_bad_light_list)
{
    rf::gl::GlDevice device;
    ASSERT_EQ(device.init(cpu_desc(1)), rf::core::EStatus::Ok);
    rf::core::CommandStream stream{};
    stream.light_count = 4;
    stream.lights = nullptr;
    auto* saved_clear = rf::gl::glClear;
    rf::gl::glClear = nullptr;
    const rf::core::EStatus status = device.submit(stream);
    rf::gl::glClear = saved_clear;
    EXPECT_EQ(status, rf::core::EStatus::BackendFailure);
}

TEST(SpriteSubmit, draw_validation_covers_edges_without_gl)
{
    CpuDraw missing;
    ASSERT_EQ(missing.device.init(cpu_desc(4)), rf::core::EStatus::Ok);
    missing.stream.draws = nullptr;
    EXPECT_EQ(missing.submit(), rf::core::EStatus::InvalidArgument);

    CpuDraw viewport;
    ASSERT_EQ(viewport.device.init(cpu_desc(4)), rf::core::EStatus::Ok);
    viewport.stream.viewport_width = 0;
    EXPECT_EQ(viewport.submit(), rf::core::EStatus::InvalidArgument);
    viewport.stream.viewport_width = 1;
    viewport.stream.viewport_height = 0;
    EXPECT_EQ(viewport.submit(), rf::core::EStatus::InvalidArgument);

    CpuDraw clip;
    ASSERT_EQ(clip.device.init(cpu_desc(4)), rf::core::EStatus::Ok);
    clip.stream.camera.clip[3] = std::numeric_limits<float>::quiet_NaN();
    EXPECT_EQ(clip.submit(), rf::core::EStatus::InvalidArgument);

    CpuDraw lights;
    ASSERT_EQ(lights.device.init(cpu_desc(4)), rf::core::EStatus::Ok);
    lights.stream.light_count = 1;
    lights.stream.lights = nullptr;
    EXPECT_EQ(lights.submit(), rf::core::EStatus::InvalidArgument);

    rf::core::Light bad{};
    bad.type = static_cast<rf::core::ELightType>(0);
    lights.stream.lights = &bad;
    EXPECT_EQ(lights.submit(), rf::core::EStatus::InvalidArgument);

    bad = directional_light(1.0f, 0.0f, 0.0f, 1.0f);
    bad.color_r = std::numeric_limits<float>::infinity();
    EXPECT_EQ(lights.submit(), rf::core::EStatus::InvalidArgument);

    bad = directional_light(1.0e30f, 0.0f, 0.0f, 1.0e30f);
    EXPECT_EQ(lights.submit(), rf::core::EStatus::InvalidArgument);

    bad = directional_light(1.0f, 0.0f, 0.0f, 1.0f);
    bad.direction_x = 0.0f;
    bad.direction_y = 0.0f;
    EXPECT_EQ(lights.submit(), rf::core::EStatus::InvalidArgument);

    rf::core::Light ambients[2] = {};
    ambients[0].type = rf::core::ELightType::Ambient;
    ambients[0].intensity = 1.0f;
    ambients[1] = ambients[0];
    lights.stream.lights = ambients;
    lights.stream.light_count = 2;
    EXPECT_EQ(lights.submit(), rf::core::EStatus::InvalidArgument);

    rf::core::Light directions[5] = {};

    for (rf::core::Light& light : directions)
    {
        light = directional_light(1.0f, 0.0f, 0.0f, 1.0f);
    }

    lights.stream.lights = directions;
    lights.stream.light_count = 5;
    EXPECT_EQ(lights.submit(), rf::core::EStatus::OutOfCapacity);

    rf::core::Light points[17] = {};

    for (rf::core::Light& light : points)
    {
        light.type = rf::core::ELightType::Point;
        light.range = 1.0f;
        light.intensity = 1.0f;
    }

    lights.stream.lights = points;
    lights.stream.light_count = 17;
    EXPECT_EQ(lights.submit(), rf::core::EStatus::OutOfCapacity);

    rf::core::LightTile tile{};
    tile.count = 16;

    for (std::uint32_t slot = 0; slot < 16; ++slot)
    {
        tile.indices[slot] = slot;
    }

    lights.stream.tiles = &tile;
    lights.stream.tile_count = 1;
    lights.stream.tile_capacity = 1;
    lights.stream.tiles_x = 1;
    lights.stream.tiles_y = 1;
    EXPECT_EQ(lights.submit(), rf::core::EStatus::StaleHandle);
    lights.stream.tiles = nullptr;
    lights.stream.tile_count = 0;
    lights.stream.tiles_x = 0;
    lights.stream.tiles_y = 0;

    points[0].range = 0.0f;
    lights.stream.light_count = 1;
    EXPECT_EQ(lights.submit(), rf::core::EStatus::InvalidArgument);

    points[0].type = rf::core::ELightType::Spot;
    points[0].range = 1.0f;
    points[0].direction_y = -1.0f;
    points[0].inner_angle = 0.4f;
    points[0].outer_angle = 0.2f;
    EXPECT_EQ(lights.submit(), rf::core::EStatus::InvalidArgument);

    points[0].outer_angle = 0.4f;
    EXPECT_EQ(lights.submit(), rf::core::EStatus::StaleHandle);

    CpuDraw normal;
    ASSERT_EQ(normal.device.init(cpu_desc(4)), rf::core::EStatus::Ok);
    normal.material.normal = {};
    EXPECT_EQ(normal.submit(), rf::core::EStatus::InvalidArgument);

    CpuDraw stale;
    ASSERT_EQ(stale.device.init(cpu_desc(4)), rf::core::EStatus::Ok);
    stale.draw.material.generation = 2;
    EXPECT_EQ(stale.submit(), rf::core::EStatus::StaleHandle);
    stale.draw.material = rf::core::MaterialHandle{1, 1};
    EXPECT_EQ(stale.submit(), rf::core::EStatus::StaleHandle);
    stale.draw.material = rf::core::MaterialHandle{0, 1};
    stale.stream.materials = nullptr;
    EXPECT_EQ(stale.submit(), rf::core::EStatus::InvalidArgument);

    CpuDraw instances;
    ASSERT_EQ(instances.device.init(cpu_desc(4)), rf::core::EStatus::Ok);
    instances.stream.instances = nullptr;
    EXPECT_EQ(instances.submit(), rf::core::EStatus::InvalidArgument);
    instances.stream.instances = &instances.instance;
    instances.draw.instance_count = 2;
    EXPECT_EQ(instances.submit(), rf::core::EStatus::InvalidArgument);

    rf::gl::GlDevice small;
    ASSERT_EQ(small.init(cpu_desc(1)), rf::core::EStatus::Ok);
    rf::core::GpuSpriteInstance many[2] = {};
    rf::core::DrawSpritesCommand draw{};
    draw.material = rf::core::MaterialHandle{0, 1};
    draw.pipeline = rf::core::PipelineHandle{0, 1};
    draw.instance_count = 2;
    rf::core::MaterialDesc material{};
    material.normal = rf::core::TextureHandle{0, 1};
    rf::core::CommandStream stream{};
    stream.draws = &draw;
    stream.draw_count = 1;
    stream.instances = many;
    stream.instance_count = 2;
    stream.viewport_width = 1;
    stream.viewport_height = 1;
    stream.camera.clip[15] = 1.0f;
    stream.materials = &material;
    stream.material_count = 1;
    EXPECT_EQ(small.submit(stream), rf::core::EStatus::OutOfCapacity);
}

TEST(SpriteSubmit, large_range_accepts_finite_edges_and_rejects_the_ends)
{
    // Capacity is checked before the copy, so a non-finite end does not
    // change OutOfCapacity. 4097 instances is 57358 words.
    constexpr std::uint32_t count = 4097;
    rf::gl::GlDevice device;
    ASSERT_EQ(device.init(cpu_desc(1)), rf::core::EStatus::Ok);
    std::vector<rf::core::GpuSpriteInstance> instances(count);

    for (rf::core::GpuSpriteInstance& instance : instances)
    {
        fill_finite_edges(instance);
    }

    EXPECT_EQ(std::bit_cast<std::uint32_t>(instances[0].world_xx), 0u);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(instances[0].world_xy), 0x80000000u);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(instances[0].world_tx) & 0x7f800000u, 0u);
    EXPECT_NE(std::bit_cast<std::uint32_t>(instances[0].world_tx), 0u);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(instances[count - 1u].world_yy),
              std::bit_cast<std::uint32_t>(std::numeric_limits<float>::max()));
    EXPECT_EQ(std::bit_cast<std::uint32_t>(instances[count - 1u].color_a),
              std::bit_cast<std::uint32_t>(std::numeric_limits<float>::max()));
    rf::core::DrawSpritesCommand draw{};
    draw.material = rf::core::MaterialHandle{0, 1};
    draw.pipeline = rf::core::PipelineHandle{0, 1};
    draw.instance_count = count;
    rf::core::MaterialDesc material{};
    material.normal = rf::core::TextureHandle{0, 1};
    rf::core::CommandStream stream{};
    stream.draws = &draw;
    stream.draw_count = 1;
    stream.instances = instances.data();
    stream.instance_count = count;
    stream.instance_capacity = count;
    stream.viewport_width = 1;
    stream.viewport_height = 1;
    stream.camera.clip[15] = 1.0f;
    stream.materials = &material;
    stream.material_count = 1;
    const std::uint64_t finite_hash = stream.command_hash();
    EXPECT_EQ(device.submit(stream), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(stream.command_hash(), finite_hash);
    instances[0].world_xx = std::numeric_limits<float>::quiet_NaN();
    const std::uint64_t first_hash = stream.command_hash();
    EXPECT_EQ(device.submit(stream), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(stream.command_hash(), first_hash);
    instances[0].world_xx = 0.0f;
    instances[count - 1u].color_a = std::numeric_limits<float>::infinity();
    const std::uint64_t last_hash = stream.command_hash();
    EXPECT_EQ(device.submit(stream), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(stream.command_hash(), last_hash);
}

TEST(SpriteSubmit, non_finite_prefix_rejects_then_draws)
{
    if (!display_is_set())
    {
        GTEST_SKIP() << "DISPLAY is unset";
    }

    request_software_renderer();
    rf::platform::GlContextDesc context_desc{};
    context_desc.major = 4;
    context_desc.minor = 1;
    context_desc.core_profile = true;
    context_desc.offscreen = true;
    context_desc.offscreen_width = 4;
    context_desc.offscreen_height = 4;
    rf::platform::GlContext context;
    const rf::core::EStatus created = context.create(nullptr, context_desc);

    if (created == rf::core::EStatus::BackendFailure)
    {
        GTEST_SKIP() << "OpenGL 4.1 core is unavailable";
    }

    ASSERT_EQ(created, rf::core::EStatus::Ok);
    ASSERT_EQ(context.make_current(), rf::core::EStatus::Ok);
    ASSERT_EQ(rf::gl::load_functions(), rf::core::EStatus::Ok);

#if !defined(_WIN32)
    const char* software = std::getenv("LIBGL_ALWAYS_SOFTWARE");

    if (software != nullptr && software[0] == '1')
    {
        ASSERT_TRUE(renderer_is_llvmpipe());
    }

#endif
    // 4097 instances is 57358 words, more than one copy block. The last
    // instance is the tail after a block boundary.
    constexpr std::uint32_t count = 4097;
    rf::gl::GlDeviceDesc device_desc{};
    device_desc.frames_in_flight = 1;
    device_desc.instance_capacity = count;
    device_desc.texture_capacity = 4;
    device_desc.buffer_capacity = 1;
    device_desc.pipeline_capacity = 1;
    rf::gl::GlDevice device;
    ASSERT_EQ(device.init(device_desc), rf::core::EStatus::Ok);
    rf::core::TextureDesc texture_desc{};
    texture_desc.width = 1;
    texture_desc.height = 1;
    texture_desc.format = rf::core::ETextureFormat::Rgba8Normal;
    rf::core::TextureHandle normal{};
    ASSERT_EQ(device.create_texture(texture_desc, normal), rf::core::EStatus::Ok);
    const std::uint8_t pixels[4] = {128, 255, 128, 255};
    rf::core::TextureUpload upload{};
    upload.pixels = pixels;
    upload.width = 1;
    upload.height = 1;
    upload.stride_bytes = 4;
    ASSERT_EQ(device.upload_texture(normal, upload), rf::core::EStatus::Ok);
    rf::core::PipelineDesc pipeline_desc{};
    pipeline_desc.blend = rf::core::EBlendMode::Opaque;
    rf::core::PipelineHandle pipeline{};
    ASSERT_EQ(device.create_pipeline(pipeline_desc, pipeline), rf::core::EStatus::Ok);
    ASSERT_EQ(device.begin_frame(0), rf::core::EStatus::Ok);
    ColorTarget target;
    ASSERT_TRUE(target.bind(1, 1));

    std::vector<rf::core::GpuSpriteInstance> instances(count);

    for (rf::core::GpuSpriteInstance& instance : instances)
    {
        fill_finite_edges(instance);
    }

    rf::core::DrawSpritesCommand draw{};
    draw.material = rf::core::MaterialHandle{0, 1};
    draw.pipeline = pipeline;
    draw.instance_count = count;
    rf::core::MaterialDesc material{};
    material.normal = normal;
    material.blend = rf::core::EBlendMode::Opaque;
    rf::core::CommandStream stream{};
    stream.draws = &draw;
    stream.draw_count = 1;
    stream.instances = instances.data();
    stream.instance_count = count;
    stream.instance_capacity = count;
    stream.viewport_width = 1;
    stream.viewport_height = 1;
    stream.camera.clip[15] = 1.0f;
    stream.clear_r = 0.0f;
    stream.clear_g = 0.25f;
    stream.clear_b = 0.5f;
    stream.clear_a = 1.0f;
    stream.materials = &material;
    stream.material_count = 1;
    RingProbe probe;
    const std::uint64_t finite_hash = stream.command_hash();
    ASSERT_EQ(device.submit(stream), rf::core::EStatus::Ok);
    EXPECT_EQ(stream.command_hash(), finite_hash);
    EXPECT_EQ(rf::gl::glGetError(), 0);
    EXPECT_EQ(g_ring_draws, 1);
    EXPECT_EQ(g_ring_fences, 1);
    EXPECT_EQ(g_ring_buffers, 1);
    rf::gl::glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    rf::gl::glClear(k_color_buffer_bit);
    EXPECT_EQ(rf::gl::glGetError(), 0);

    instances[0].world_xx = std::numeric_limits<float>::quiet_NaN();
    const std::uint64_t first_hash = stream.command_hash();
    EXPECT_EQ(device.submit(stream), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(stream.command_hash(), first_hash);
    EXPECT_EQ(rf::gl::glGetError(), 0);
    EXPECT_EQ(g_ring_draws, 1);
    EXPECT_EQ(g_ring_fences, 1);
    EXPECT_EQ(g_ring_buffers, 2);
    std::uint8_t cleared[4] = {};
    rf::gl::GLint alignment = 4;
    rf::gl::glGetIntegerv(k_pack_alignment, &alignment);
    rf::gl::glPixelStorei(k_pack_alignment, 1);
    rf::gl::glReadPixels(0, 0, 1, 1, k_rgba, k_unsigned_byte, cleared);
    rf::gl::glPixelStorei(k_pack_alignment, alignment);
    EXPECT_EQ(cleared[0], 0);
    EXPECT_EQ(cleared[1], 64);
    EXPECT_EQ(cleared[2], 128);
    EXPECT_EQ(cleared[3], 255);
    EXPECT_EQ(rf::gl::glGetError(), 0);

    instances[0].world_xx = 0.0f;
    instances[count - 1u].color_a = std::numeric_limits<float>::infinity();
    const std::uint64_t last_hash = stream.command_hash();
    EXPECT_EQ(device.submit(stream), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(stream.command_hash(), last_hash);
    EXPECT_EQ(rf::gl::glGetError(), 0);
    EXPECT_EQ(g_ring_draws, 1);
    EXPECT_EQ(g_ring_fences, 1);
    EXPECT_EQ(g_ring_buffers, 2);

    instances[count - 1u].color_a = std::numeric_limits<float>::max();
    const std::uint64_t restored_hash = stream.command_hash();
    EXPECT_EQ(restored_hash, finite_hash);
    ASSERT_EQ(device.submit(stream), rf::core::EStatus::Ok);
    EXPECT_EQ(stream.command_hash(), restored_hash);
    EXPECT_EQ(rf::gl::glGetError(), 0);
    EXPECT_EQ(g_ring_draws, 2);
    EXPECT_EQ(g_ring_fences, 2);
    EXPECT_EQ(g_ring_buffers, 2);

    rf::core::GpuSpriteInstance gap[2] = {};
    fill_finite_edges(gap[0]);
    fill_sprite(gap[0], 2.0f, 0.0f);
    gap[1].world_ty = std::numeric_limits<float>::quiet_NaN();
    rf::core::DrawSpritesCommand gap_draw{};
    gap_draw.material = rf::core::MaterialHandle{0, 1};
    gap_draw.pipeline = pipeline;
    gap_draw.instance_count = 1;
    rf::core::CommandStream gap_stream{};
    gap_stream.draws = &gap_draw;
    gap_stream.draw_count = 1;
    gap_stream.instances = gap;
    gap_stream.instance_count = 2;
    gap_stream.instance_capacity = 2;
    gap_stream.viewport_width = 1;
    gap_stream.viewport_height = 1;
    gap_stream.camera.clip[15] = 1.0f;
    gap_stream.materials = &material;
    gap_stream.material_count = 1;
    const std::uint64_t gap_hash = gap_stream.command_hash();
    EXPECT_EQ(device.submit(gap_stream), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(gap_stream.command_hash(), gap_hash);
    EXPECT_EQ(rf::gl::glGetError(), 0);
    EXPECT_EQ(g_ring_draws, 2);
    EXPECT_EQ(g_ring_fences, 2);
    gap[1].world_ty = 0.0f;
    ASSERT_EQ(device.submit(gap_stream), rf::core::EStatus::Ok);
    EXPECT_EQ(g_ring_draws, 3);
    EXPECT_EQ(rf::gl::glGetError(), 0);
}

TEST(SpriteGolden, files_match_the_lighting_formula)
{
    EXPECT_EQ(directional_red(), 255);

    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> center;
    ASSERT_TRUE(load_golden(k_center_path, width, height, center));
    ASSERT_EQ(width, 1u);
    ASSERT_EQ(height, 1u);
    ASSERT_EQ(center.size(), 4u);
    EXPECT_EQ(center[0], 255);
    EXPECT_EQ(center[1], 0);
    EXPECT_EQ(center[2], 0);
    EXPECT_EQ(center[3], 255);

    std::vector<std::uint8_t> upright;
    ASSERT_TRUE(load_golden(k_y_up_path, width, height, upright));
    ASSERT_EQ(width, 4u);
    ASSERT_EQ(height, 4u);
    ASSERT_EQ(upright.size(), 64u);

    for (std::size_t index = 0; index < 32; ++index)
    {
        EXPECT_EQ(upright[index], 0);
    }

    for (std::size_t pixel = 8; pixel < 16; ++pixel)
    {
        EXPECT_EQ(upright[pixel * 4], 255);
        EXPECT_EQ(upright[pixel * 4 + 1], 0);
        EXPECT_EQ(upright[pixel * 4 + 2], 0);
        EXPECT_EQ(upright[pixel * 4 + 3], 255);
    }
}

class SpriteGpu : public testing::Test
{
protected:
    void SetUp() override
    {
        if (!display_is_set())
        {
            GTEST_SKIP() << "DISPLAY is unset";
        }

        request_software_renderer();
        rf::platform::GlContextDesc desc{};
        desc.major = 4;
        desc.minor = 1;
        desc.core_profile = true;
        desc.offscreen = true;
        desc.offscreen_width = 4;
        desc.offscreen_height = 4;
        const rf::core::EStatus created = context_.create(nullptr, desc);

        if (created == rf::core::EStatus::BackendFailure)
        {
            GTEST_SKIP() << "OpenGL 4.1 core is unavailable";
        }

        ASSERT_EQ(created, rf::core::EStatus::Ok);
        ASSERT_EQ(context_.make_current(), rf::core::EStatus::Ok);
        ASSERT_EQ(rf::gl::load_functions(), rf::core::EStatus::Ok);

#if !defined(_WIN32)
        const char* software = std::getenv("LIBGL_ALWAYS_SOFTWARE");

        if (software != nullptr && software[0] == '1')
        {
            ASSERT_TRUE(renderer_is_llvmpipe());
        }

#endif
        rf::gl::GlDeviceDesc device_desc{};
        device_desc.frames_in_flight = 2;
        device_desc.instance_capacity = 8;
        device_desc.texture_capacity = 8;
        device_desc.buffer_capacity = 1;
        device_desc.pipeline_capacity = 4;
        ASSERT_EQ(device_.init(device_desc), rf::core::EStatus::Ok);
        ASSERT_TRUE(
            make_texture(rf::core::ETextureFormat::Rgba8Unorm, 255, 255, 255, 255, albedo_));
        ASSERT_TRUE(
            make_texture(rf::core::ETextureFormat::Rgba8Unorm, 255, 255, 255, 0, clear_albedo_));
        ASSERT_TRUE(
            make_texture(rf::core::ETextureFormat::Rgba8Normal, 128, 255, 128, 255, normal_up_));
        ASSERT_TRUE(
            make_texture(rf::core::ETextureFormat::Rgba8Normal, 128, 128, 255, 255, normal_flat_));
        ASSERT_TRUE(
            make_texture(rf::core::ETextureFormat::Rgba8Normal, 255, 128, 128, 255, normal_right_));
        ASSERT_EQ(make_pipeline(rf::core::EBlendMode::Opaque, opaque_), rf::core::EStatus::Ok);
        ASSERT_EQ(make_pipeline(rf::core::EBlendMode::Alpha, alpha_), rf::core::EStatus::Ok);
        ASSERT_EQ(device_.begin_frame(0), rf::core::EStatus::Ok);
    }

    void TearDown() override
    {
        context_.destroy();
    }

    bool make_texture(rf::core::ETextureFormat format,
                      std::uint8_t red,
                      std::uint8_t green,
                      std::uint8_t blue,
                      std::uint8_t alpha,
                      rf::core::TextureHandle& out)
    {
        rf::core::TextureDesc desc{};
        desc.width = 1;
        desc.height = 1;
        desc.format = format;

        if (device_.create_texture(desc, out) != rf::core::EStatus::Ok)
        {
            return false;
        }

        const std::uint8_t pixels[4] = {red, green, blue, alpha};
        rf::core::TextureUpload upload{};
        upload.pixels = pixels;
        upload.width = 1;
        upload.height = 1;
        upload.stride_bytes = 4;
        return device_.upload_texture(out, upload) == rf::core::EStatus::Ok;
    }

    rf::core::EStatus make_pipeline(rf::core::EBlendMode blend, rf::core::PipelineHandle& out)
    {
        rf::core::PipelineDesc desc{};
        desc.blend = blend;
        return device_.create_pipeline(desc, out);
    }

    bool read_pixels(std::uint32_t width, std::uint32_t height, std::vector<std::uint8_t>& pixels)
    {
        pixels.assign(static_cast<std::size_t>(width) * height * 4, 0);
        rf::gl::GLint alignment = 4;
        rf::gl::glGetIntegerv(k_pack_alignment, &alignment);
        rf::gl::glPixelStorei(k_pack_alignment, 1);
        rf::gl::glReadPixels(0,
                             0,
                             static_cast<rf::gl::GLsizei>(width),
                             static_cast<rf::gl::GLsizei>(height),
                             k_rgba,
                             k_unsigned_byte,
                             pixels.data());
        rf::gl::glPixelStorei(k_pack_alignment, alignment);
        return rf::gl::glGetError() == 0;
    }

    void arm(rf::core::CommandStream& stream,
             rf::core::CameraMatrices matrices,
             std::uint32_t width,
             std::uint32_t height)
    {
        stream.camera = matrices;
        stream.viewport_x = 0;
        stream.viewport_y = 0;
        stream.viewport_width = width;
        stream.viewport_height = height;
    }

    rf::platform::GlContext context_;
    rf::gl::GlDevice device_;
    rf::core::TextureHandle albedo_{};
    rf::core::TextureHandle clear_albedo_{};
    rf::core::TextureHandle normal_up_{};
    rf::core::TextureHandle normal_flat_{};
    rf::core::TextureHandle normal_right_{};
    rf::core::PipelineHandle opaque_{};
    rf::core::PipelineHandle alpha_{};
};

struct Prepared
{
    rf::core::GpuSpriteInstance instance{};
    rf::core::DrawSpritesCommand draw{};
    rf::core::MaterialDesc material{};
    rf::core::Light lights[8]{};
    rf::core::CommandStream stream{};

    void bind(rf::core::TextureHandle albedo,
              rf::core::TextureHandle normal,
              rf::core::PipelineHandle pipeline)
    {
        material.albedo = albedo;
        material.normal = normal;
        material.blend = rf::core::EBlendMode::Opaque;
        draw.material = rf::core::MaterialHandle{0, 1};
        draw.pipeline = pipeline;
        draw.instance_count = 1;
        stream.draws = &draw;
        stream.draw_count = 1;
        stream.draw_capacity = 1;
        stream.instances = &instance;
        stream.instance_count = 1;
        stream.instance_capacity = 1;
        stream.materials = &material;
        stream.material_count = 1;
        stream.lights = lights;
    }
};

TEST_F(SpriteGpu, center_pixel_matches_the_golden)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(1, 1));
    rf::core::CommandStream clear{};
    clear.clear_r = 0.0f;
    clear.clear_g = 0.25f;
    clear.clear_b = 0.5f;
    clear.clear_a = 1.0f;
    ASSERT_EQ(device_.submit(clear), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> pixels;
    ASSERT_TRUE(read_pixels(1, 1, pixels));
    EXPECT_EQ(pixels[0], 0);
    EXPECT_EQ(pixels[1], 64);
    EXPECT_EQ(pixels[2], 128);
    EXPECT_EQ(pixels[3], 255);

    rf::core::Camera camera{};
    camera.center_x = 0.0625f;
    camera.center_y = 0.0625f;
    camera.half_extent_y = 1.0f;
    camera.aspect = 1.0f;
    camera.viewport_width = 1;
    camera.viewport_height = 1;
    rf::core::CameraMatrices matrices{};
    ASSERT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::Ok);
    Prepared prepared;
    fill_sprite(prepared.instance, 2.0f, 0.0f);
    prepared.bind(albedo_, normal_up_, opaque_);
    prepared.lights[0] = directional_light(1.0f, 0.0f, 0.0f, 1.0f);
    prepared.stream.light_count = 1;
    prepared.stream.camera = matrices;
    prepared.stream.viewport_width = 1;
    prepared.stream.viewport_height = 1;
    const rf::core::CommandStream before = prepared.stream;
    const std::uint64_t hash = before.command_hash();
    ASSERT_EQ(device_.submit(prepared.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(std::memcmp(&before, &prepared.stream, sizeof(before)), 0);
    EXPECT_EQ(prepared.stream.command_hash(), hash);
    EXPECT_EQ(rf::gl::glGetError(), 0u);
    ASSERT_TRUE(read_pixels(1, 1, pixels));
    expect_shade(pixels, 0, directional_red(), 0, 0);
}

TEST_F(SpriteGpu, y_up_center_pivot_matches_the_golden)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(4, 4));
    rf::core::Camera camera{};
    camera.half_extent_y = 1.0f;
    camera.aspect = 1.0f;
    camera.viewport_width = 4;
    camera.viewport_height = 4;
    rf::core::CameraMatrices matrices{};
    ASSERT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::Ok);
    Prepared prepared;
    fill_sprite(prepared.instance, 1.0f, 0.5f);
    prepared.bind(albedo_, normal_up_, opaque_);
    prepared.lights[0] = directional_light(1.0f, 0.0f, 0.0f, 1.0f);
    prepared.stream.light_count = 1;
    prepared.stream.camera = matrices;
    prepared.stream.viewport_width = 4;
    prepared.stream.viewport_height = 4;
    ASSERT_EQ(device_.submit(prepared.stream), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> pixels;
    ASSERT_TRUE(read_pixels(4, 4, pixels));
    const int lit = directional_red();

    for (std::uint32_t y = 0; y < 4; ++y)
    {
        for (std::uint32_t x = 0; x < 4; ++x)
        {
            const float world_y = (static_cast<float>(y) + 0.5f) / 4.0f * 2.0f - 1.0f;
            const std::size_t offset = (static_cast<std::size_t>(y) * 4u + x) * 4u;
            // world_yy is 1 and world_ty is 0.5, so the quad covers world y [0, 1].
            // Pixel centers sit 0.25 away from that edge.

            if (world_y >= 0.0f)
            {
                expect_shade(pixels, offset, lit, 0, 0);
            }
            else
            {
                EXPECT_EQ(pixels[offset], 0);
                EXPECT_EQ(pixels[offset + 1], 0);
                EXPECT_EQ(pixels[offset + 2], 0);
                EXPECT_EQ(pixels[offset + 3], 0);
            }
        }
    }
}

TEST_F(SpriteGpu, flat_normal_is_darker_than_one_facing_the_light)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(1, 1));
    rf::core::Camera camera{};
    camera.center_x = 0.0625f;
    camera.center_y = 0.0625f;
    camera.half_extent_y = 1.0f;
    camera.aspect = 1.0f;
    camera.viewport_width = 1;
    camera.viewport_height = 1;
    rf::core::CameraMatrices matrices{};
    ASSERT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::Ok);

    Prepared facing;
    fill_sprite(facing.instance, 2.0f, 0.0f);
    facing.bind(albedo_, normal_up_, opaque_);
    facing.lights[0] = directional_light(1.0f, 0.0f, 0.0f, 1.0f);
    facing.stream.light_count = 1;
    facing.stream.camera = matrices;
    facing.stream.viewport_width = 1;
    facing.stream.viewport_height = 1;
    ASSERT_EQ(device_.submit(facing.stream), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> bright;
    ASSERT_TRUE(read_pixels(1, 1, bright));

    Prepared flat;
    fill_sprite(flat.instance, 2.0f, 0.0f);
    flat.bind(albedo_, normal_flat_, opaque_);
    flat.lights[0] = facing.lights[0];
    flat.stream.light_count = 1;
    flat.stream.camera = matrices;
    flat.stream.viewport_width = 1;
    flat.stream.viewport_height = 1;
    ASSERT_EQ(device_.submit(flat.stream), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> dark;
    ASSERT_TRUE(read_pixels(1, 1, dark));
    EXPECT_GT(bright[0], dark[0]);
}

TEST_F(SpriteGpu, rotated_tangent_faces_the_same_light)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(1, 1));
    rf::core::Camera camera{};
    camera.center_x = 0.0625f;
    camera.center_y = 0.0625f;
    camera.half_extent_y = 1.0f;
    camera.aspect = 1.0f;
    camera.viewport_width = 1;
    camera.viewport_height = 1;
    rf::core::CameraMatrices matrices{};
    ASSERT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::Ok);
    Prepared prepared;
    prepared.instance = {};
    prepared.instance.world_xy = -2.0f;
    prepared.instance.world_yx = 2.0f;
    prepared.instance.u1 = 1.0f;
    prepared.instance.v1 = 1.0f;
    prepared.instance.color_r = 1.0f;
    prepared.instance.color_g = 1.0f;
    prepared.instance.color_b = 1.0f;
    prepared.instance.color_a = 1.0f;
    prepared.bind(albedo_, normal_right_, opaque_);
    prepared.lights[0] = directional_light(1.0f, 0.0f, 0.0f, 1.0f);
    prepared.stream.light_count = 1;
    prepared.stream.camera = matrices;
    prepared.stream.viewport_width = 1;
    prepared.stream.viewport_height = 1;
    ASSERT_EQ(device_.submit(prepared.stream), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> pixels;
    ASSERT_TRUE(read_pixels(1, 1, pixels));
    expect_shade(pixels, 0, directional_red(), 0, 0);
}

TEST_F(SpriteGpu, zero_one_and_many_lights)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(1, 1));
    rf::core::Camera camera{};
    camera.center_x = 0.0625f;
    camera.center_y = 0.0625f;
    camera.half_extent_y = 1.0f;
    camera.aspect = 1.0f;
    camera.viewport_width = 1;
    camera.viewport_height = 1;
    rf::core::CameraMatrices matrices{};
    ASSERT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::Ok);
    Prepared prepared;
    fill_sprite(prepared.instance, 2.0f, 0.0f);
    prepared.bind(albedo_, normal_up_, opaque_);
    prepared.stream.camera = matrices;
    prepared.stream.viewport_width = 1;
    prepared.stream.viewport_height = 1;
    prepared.stream.light_count = 0;
    ASSERT_EQ(device_.submit(prepared.stream), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> pixels;
    ASSERT_TRUE(read_pixels(1, 1, pixels));
    expect_channel(pixels[0], 0, k_shade_tolerance);
    expect_channel(pixels[1], 0, k_shade_tolerance);
    expect_channel(pixels[2], 0, k_shade_tolerance);
    EXPECT_EQ(pixels[3], 255);

    prepared.lights[0] = directional_light(0.5f, 0.0f, 0.0f, 1.0f);
    prepared.lights[1] = directional_light(0.0f, 0.5f, 0.0f, 1.0f);
    prepared.stream.light_count = 2;
    ASSERT_EQ(device_.submit(prepared.stream), rf::core::EStatus::Ok);
    ASSERT_TRUE(read_pixels(1, 1, pixels));
    const float lambert = facing_normal().y > 0.0f ? facing_normal().y : 0.0f;
    expect_channel(pixels[0], store_channel(0.5f * lambert), k_shade_tolerance);
    expect_channel(pixels[1], store_channel(0.5f * lambert), k_shade_tolerance);
}

TEST_F(SpriteGpu, point_and_spot_follow_the_normal)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(4, 4));
    rf::core::Camera camera{};
    camera.half_extent_y = 1.0f;
    camera.aspect = 1.0f;
    camera.viewport_width = 4;
    camera.viewport_height = 4;
    rf::core::CameraMatrices matrices{};
    ASSERT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::Ok);
    Prepared point;
    fill_sprite(point.instance, 2.0f, 0.0f);
    point.bind(albedo_, normal_up_, opaque_);
    point.lights[0].type = rf::core::ELightType::Point;
    point.lights[0].position_y = 1.0f;
    point.lights[0].color_g = 1.0f;
    point.lights[0].intensity = 1.0f;
    point.lights[0].range = 4.0f;
    point.stream.light_count = 1;
    point.stream.camera = matrices;
    point.stream.viewport_width = 4;
    point.stream.viewport_height = 4;
    ASSERT_EQ(device_.submit(point.stream), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> facing;
    ASSERT_TRUE(read_pixels(4, 4, facing));

    Prepared flat;
    fill_sprite(flat.instance, 2.0f, 0.0f);
    flat.bind(albedo_, normal_flat_, opaque_);
    flat.lights[0] = point.lights[0];
    flat.stream.light_count = 1;
    flat.stream.camera = matrices;
    flat.stream.viewport_width = 4;
    flat.stream.viewport_height = 4;
    ASSERT_EQ(device_.submit(flat.stream), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> dark;
    ASSERT_TRUE(read_pixels(4, 4, dark));
    const std::size_t pixel = (2u * 4u + 3u) * 4u + 1u;
    EXPECT_GT(facing[pixel], dark[pixel]);

    Prepared spot;
    fill_sprite(spot.instance, 2.0f, 0.0f);
    spot.bind(albedo_, normal_up_, opaque_);
    spot.lights[0].type = rf::core::ELightType::Spot;
    spot.lights[0].position_y = 2.0f;
    spot.lights[0].direction_y = -1.0f;
    spot.lights[0].color_b = 1.0f;
    spot.lights[0].intensity = 1.0f;
    spot.lights[0].range = 8.0f;
    spot.lights[0].inner_angle = 0.0f;
    spot.lights[0].outer_angle = 0.6f;
    spot.stream.light_count = 1;
    spot.stream.camera = matrices;
    spot.stream.viewport_width = 4;
    spot.stream.viewport_height = 4;
    ASSERT_EQ(device_.submit(spot.stream), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> aimed;
    ASSERT_TRUE(read_pixels(4, 4, aimed));
    spot.lights[0].direction_y = 1.0f;
    ASSERT_EQ(device_.submit(spot.stream), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> away;
    ASSERT_TRUE(read_pixels(4, 4, away));
    const std::size_t blue = (2u * 4u + 3u) * 4u + 2u;
    EXPECT_GT(aimed[blue], away[blue]);
}

TEST_F(SpriteGpu, empty_albedo_is_white_and_alpha_blend_keeps_a_clear_source)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(1, 1));
    rf::core::Camera camera{};
    camera.center_x = 0.0625f;
    camera.center_y = 0.0625f;
    camera.half_extent_y = 1.0f;
    camera.aspect = 1.0f;
    camera.viewport_width = 1;
    camera.viewport_height = 1;
    rf::core::CameraMatrices matrices{};
    ASSERT_EQ(rf::core::camera_matrices(camera, matrices), rf::core::EStatus::Ok);
    Prepared prepared;
    fill_sprite(prepared.instance, 2.0f, 0.0f);
    prepared.bind({}, normal_up_, opaque_);
    prepared.lights[0] = directional_light(1.0f, 0.0f, 0.0f, 1.0f);
    prepared.stream.light_count = 1;
    prepared.stream.camera = matrices;
    prepared.stream.viewport_width = 1;
    prepared.stream.viewport_height = 1;
    ASSERT_EQ(device_.submit(prepared.stream), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> pixels;
    ASSERT_TRUE(read_pixels(1, 1, pixels));
    expect_shade(pixels, 0, directional_red(), 0, 0);

    prepared.bind(clear_albedo_, normal_up_, alpha_);
    prepared.stream.light_count = 1;
    prepared.lights[0] = directional_light(1.0f, 0.0f, 0.0f, 1.0f);
    prepared.stream.clear_g = 1.0f;
    prepared.stream.clear_a = 1.0f;
    prepared.stream.camera = matrices;
    prepared.stream.viewport_width = 1;
    prepared.stream.viewport_height = 1;
    ASSERT_EQ(device_.submit(prepared.stream), rf::core::EStatus::Ok);
    ASSERT_TRUE(read_pixels(1, 1, pixels));
    EXPECT_EQ(pixels[0], 0);
    EXPECT_EQ(pixels[1], 255);
    EXPECT_EQ(pixels[3], 255);
}

TEST_F(SpriteGpu, missing_normal_and_a_closed_frame_leave_the_target)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(1, 1));
    rf::core::CommandStream clear{};
    clear.clear_r = 0.0f;
    clear.clear_g = 1.0f;
    clear.clear_b = 0.0f;
    clear.clear_a = 1.0f;
    ASSERT_EQ(device_.submit(clear), rf::core::EStatus::Ok);
    std::vector<std::uint8_t> before;
    ASSERT_TRUE(read_pixels(1, 1, before));

    Prepared prepared;
    fill_sprite(prepared.instance, 2.0f, 0.0f);
    prepared.bind(albedo_, normal_up_, opaque_);
    prepared.material.normal = {};
    prepared.lights[0] = directional_light(1.0f, 0.0f, 0.0f, 1.0f);
    prepared.stream.light_count = 1;
    prepared.stream.viewport_width = 1;
    prepared.stream.viewport_height = 1;
    prepared.stream.camera.clip[15] = 1.0f;
    EXPECT_EQ(device_.submit(prepared.stream), rf::core::EStatus::InvalidArgument);
    std::vector<std::uint8_t> after;
    ASSERT_TRUE(read_pixels(1, 1, after));
    EXPECT_EQ(before, after);

    rf::gl::GlDevice local;
    rf::gl::GlDeviceDesc desc{};
    desc.frames_in_flight = 1;
    desc.instance_capacity = 4;
    desc.texture_capacity = 2;
    desc.buffer_capacity = 1;
    desc.pipeline_capacity = 1;
    ASSERT_EQ(local.init(desc), rf::core::EStatus::Ok);
    rf::core::TextureHandle normal{};
    rf::core::TextureDesc texture_desc{};
    texture_desc.width = 1;
    texture_desc.height = 1;
    texture_desc.format = rf::core::ETextureFormat::Rgba8Normal;
    ASSERT_EQ(local.create_texture(texture_desc, normal), rf::core::EStatus::Ok);
    const std::uint8_t texel[4] = {128, 255, 128, 255};
    rf::core::TextureUpload upload{};
    upload.pixels = texel;
    upload.width = 1;
    upload.height = 1;
    upload.stride_bytes = 4;
    ASSERT_EQ(local.upload_texture(normal, upload), rf::core::EStatus::Ok);
    rf::core::PipelineHandle pipeline{};
    rf::core::PipelineDesc pipeline_desc{};
    pipeline_desc.blend = rf::core::EBlendMode::Opaque;
    ASSERT_EQ(local.create_pipeline(pipeline_desc, pipeline), rf::core::EStatus::Ok);
    Prepared closed;
    fill_sprite(closed.instance, 2.0f, 0.0f);
    closed.material.normal = normal;
    closed.draw.pipeline = pipeline;
    closed.draw.material = rf::core::MaterialHandle{0, 1};
    closed.draw.instance_count = 1;
    closed.stream.draws = &closed.draw;
    closed.stream.draw_count = 1;
    closed.stream.instances = &closed.instance;
    closed.stream.instance_count = 1;
    closed.stream.materials = &closed.material;
    closed.stream.material_count = 1;
    closed.stream.viewport_width = 1;
    closed.stream.viewport_height = 1;
    closed.stream.camera.clip[15] = 1.0f;
    EXPECT_EQ(local.submit(closed.stream), rf::core::EStatus::InvalidArgument);
    ASSERT_TRUE(read_pixels(1, 1, after));
    EXPECT_EQ(before, after);
    EXPECT_EQ(rf::gl::glGetError(), 0u);
}

namespace
{
    float saturate(float value)
    {
        if (value < 0.0f)
        {
            return 0.0f;
        }

        if (value > 1.0f)
        {
            return 1.0f;
        }

        return value;
    }

    Vec3 add_directional(Vec3 sum, Vec3 normal, const rf::core::Light& light)
    {
        const float len2 =
            light.direction_x * light.direction_x + light.direction_y * light.direction_y;
        const float inv = 1.0f / std::sqrt(len2);
        const Vec3 toward = vec3(-light.direction_x * inv, -light.direction_y * inv, 0.0f);
        float ndotl = dot3(normal, toward);

        if (ndotl < 0.0f)
        {
            ndotl = 0.0f;
        }

        sum.x += light.color_r * light.intensity * ndotl;
        sum.y += light.color_g * light.intensity * ndotl;
        sum.z += light.color_b * light.intensity * ndotl;
        return sum;
    }

    Vec3 add_point_or_spot(Vec3 sum,
                           Vec3 normal,
                           float world_x,
                           float world_y,
                           const rf::core::Light& light)
    {
        const float red = light.color_r * light.intensity;
        const float green = light.color_g * light.intensity;
        const float blue = light.color_b * light.intensity;
        const float vx = light.position_x - world_x;
        const float vy = light.position_y - world_y;
        const float dist2 = vx * vx + vy * vy;
        const bool spot = light.type == rf::core::ELightType::Spot;
        Vec3 toward = vec3(0.0f, 0.0f, 1.0f);
        float atten = 1.0f;

        if (dist2 == 0.0f)
        {
            if (spot)
            {
                atten = 0.0f;
            }
        }
        else
        {
            const float dist = std::sqrt(dist2);
            toward = vec3(vx / dist, vy / dist, 0.0f);
            const float falloff = saturate(1.0f - dist / light.range);
            atten = falloff * falloff;

            if (spot)
            {
                const float axis2 =
                    light.direction_x * light.direction_x + light.direction_y * light.direction_y;
                const float inv = 1.0f / std::sqrt(axis2);
                const float cos_theta =
                    -(toward.x * light.direction_x * inv + toward.y * light.direction_y * inv);
                const float cos_inner = std::cos(light.inner_angle);
                const float cos_outer = std::cos(light.outer_angle);
                float cone = 0.0f;

                if (cos_theta >= cos_outer)
                {
                    if (cos_inner <= cos_outer)
                    {
                        cone = 1.0f;
                    }
                    else
                    {
                        cone = saturate((cos_theta - cos_outer) / (cos_inner - cos_outer));
                    }
                }

                atten *= cone;
            }
        }

        float ndotl = dot3(normal, toward);

        if (ndotl < 0.0f)
        {
            ndotl = 0.0f;
        }

        sum.x += red * atten * ndotl;
        sum.y += green * atten * ndotl;
        sum.z += blue * atten * ndotl;
        return sum;
    }
} // namespace

TEST_F(SpriteGpu, tiled_shade_matches_the_unculled_reference)
{
    constexpr std::uint32_t k_size = 4;
    ColorTarget target;
    ASSERT_TRUE(target.bind(k_size, k_size));
    rf::core::MaterialDesc material{};
    material.albedo = albedo_;
    material.normal = normal_up_;
    material.blend = rf::core::EBlendMode::Opaque;
    rf::core::SpriteInstance sprite{};
    sprite.scale_x = 1.0f;
    sprite.scale_y = 1.0f;
    sprite.width = 2.0f;
    sprite.height = 2.0f;
    sprite.uv_rect[2] = 1.0f;
    sprite.uv_rect[3] = 1.0f;
    sprite.color[0] = 1.0f;
    sprite.color[1] = 1.0f;
    sprite.color[2] = 1.0f;
    sprite.color[3] = 1.0f;
    sprite.material = rf::core::MaterialHandle{0, 1};
    rf::core::Light lights[18] = {};
    lights[0] = directional_light(0.25f, 0.0f, 0.0f, 1.0f);
    lights[1].type = rf::core::ELightType::Point;
    lights[1].position_y = 0.15f;
    lights[1].color_g = 1.0f;
    lights[1].intensity = 0.8f;
    lights[1].range = 3.0f;
    lights[1].tie = 1;
    lights[2].type = rf::core::ELightType::Spot;
    lights[2].position_y = 0.7f;
    lights[2].direction_y = -1.0f;
    lights[2].color_b = 1.0f;
    lights[2].intensity = 0.9f;
    lights[2].range = 4.0f;
    lights[2].inner_angle = 0.15f;
    lights[2].outer_angle = 0.9f;
    lights[2].tie = 2;
    lights[3].type = rf::core::ELightType::Spot;
    lights[3].position_y = 0.7f;
    lights[3].direction_y = 1.0f;
    lights[3].color_r = 1.0f;
    lights[3].intensity = 1.0f;
    lights[3].range = 4.0f;
    lights[3].outer_angle = 0.25f;
    lights[3].tie = 3;

    for (std::uint32_t i = 4; i < 18; ++i)
    {
        lights[i].type = rf::core::ELightType::Point;
        lights[i].position_x = 6.0f;
        lights[i].range = 0.2f;
        lights[i].intensity = 4.0f;
        lights[i].color_r = 1.0f;
        lights[i].tie = i;
    }

    rf::core::LightTile tiles[1] = {};
    rf::core::DrawSpritesCommand draws[1] = {};
    rf::core::GpuSpriteInstance instances[1] = {};
    rf::core::SpritePosition positions[1]{};
    rf::core::SpriteSize sizes[1]{};
    rf::core::SpriteRotation rotations[1]{};
    rf::core::SpriteUv uvs[1]{};
    rf::core::SpriteColor colors[1]{};
    rf::core::SpriteBatchKey keys[1]{};
    rf::core::RenderScene scene{};
    scene.camera.half_extent_y = 1.0f;
    scene.camera.aspect = 1.0f;
    scene.camera.viewport_width = k_size;
    scene.camera.viewport_height = k_size;
    scene.positions = positions;
    scene.sizes = sizes;
    scene.rotations = rotations;
    scene.uvs = uvs;
    scene.colors = colors;
    scene.batch_keys = keys;
    scene.sprite_capacity = 1;
    ASSERT_EQ(rf::core::fill_sprites(scene, &sprite, 1), rf::core::EStatus::Ok);
    scene.materials = &material;
    scene.material_count = 1;
    scene.material_capacity = 1;
    scene.lights = lights;
    scene.light_count = 18;
    scene.light_capacity = 18;
    rf::core::CommandStream stream{};
    stream.draws = draws;
    stream.draw_capacity = 1;
    stream.instances = instances;
    stream.instance_capacity = 1;
    stream.materials = &material;
    stream.material_count = 1;
    stream.tiles = tiles;
    stream.tile_capacity = 1;
    rf::core::BuildDesc desc{};
    desc.thread_count = 1;
    ASSERT_EQ(rf::core::build_commands(scene, desc, stream), rf::core::EStatus::Ok);
    EXPECT_EQ(stream.tile_count, 1u);
    EXPECT_EQ(stream.stats.clipped_lights, 0u);
    EXPECT_GT(tiles[0].count, 0u);
    EXPECT_LT(tiles[0].count, 16u);
    const std::uint64_t hash = stream.command_hash();
    ASSERT_EQ(device_.submit(stream), rf::core::EStatus::Ok);
    EXPECT_EQ(stream.command_hash(), hash);
    std::vector<std::uint8_t> pixels;
    ASSERT_TRUE(read_pixels(k_size, k_size, pixels));
    const Vec3 normal = facing_normal();
    std::vector<std::uint8_t> reference(pixels.size(), 0);

    for (std::uint32_t y = 0; y < k_size; ++y)
    {
        for (std::uint32_t x = 0; x < k_size; ++x)
        {
            const float world_x =
                (static_cast<float>(x) + 0.5f) / static_cast<float>(k_size) * 2.0f - 1.0f;
            const float world_y =
                (static_cast<float>(y) + 0.5f) / static_cast<float>(k_size) * 2.0f - 1.0f;
            Vec3 sum = vec3(0.0f, 0.0f, 0.0f);
            sum = add_directional(sum, normal, lights[0]);

            for (std::uint32_t i = 1; i < 18; ++i)
            {
                sum = add_point_or_spot(sum, normal, world_x, world_y, lights[i]);
            }

            const std::size_t pixel = (static_cast<std::size_t>(y) * k_size + x) * 4u;
            reference[pixel] = store_channel(sum.x);
            reference[pixel + 1] = store_channel(sum.y);
            reference[pixel + 2] = store_channel(sum.z);
            reference[pixel + 3] = 255;
        }
    }

    ASSERT_EQ(pixels.size(), reference.size());

    for (std::size_t index = 0; index < pixels.size(); ++index)
    {
        const int tolerance = index % 4u == 3u ? 0 : k_shade_tolerance;
        expect_channel(pixels[index], static_cast<int>(reference[index]), tolerance);

        const int delta =
            static_cast<int>(pixels[index]) > static_cast<int>(reference[index])
                ? static_cast<int>(pixels[index]) - static_cast<int>(reference[index])
                : static_cast<int>(reference[index]) - static_cast<int>(pixels[index]);

        if (delta > tolerance)
        {
            return;
        }
    }
}
