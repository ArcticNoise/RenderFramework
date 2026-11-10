#include "generated/gl_functions.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <rf/core/EBlendMode.hpp>
#include <rf/core/ELightType.hpp>
#include <rf/core/EStatus.hpp>
#include <rf/core/ETextureFormat.hpp>
#include <rf/core/build_commands.hpp>
#include <rf/core/build_desc.hpp>
#include <rf/core/command_stream.hpp>
#include <rf/core/draw_sprites_command.hpp>
#include <rf/core/gpu_sprite_instance.hpp>
#include <rf/core/light.hpp>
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
#include <vector>

#if defined(_WIN32)
#define RF_GL_TEST_API __stdcall
#else
#define RF_GL_TEST_API
#endif

namespace
{
    constexpr std::uint32_t k_sprite_count = 8;
    constexpr std::uint32_t k_instance_stride = 80;
    constexpr rf::gl::GLbitfield k_map_access = 0x0002u | 0x0004u | 0x0020u;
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

    int g_map_calls = 0;
    int g_draw_calls = 0;
    int g_wait_calls = 0;
    int g_fence_calls = 0;
    int g_sub_calls = 0;
    int g_data_calls = 0;
    int g_delete_sync_calls = 0;
    rf::gl::GLintptr g_map_offset = -1;
    rf::gl::GLsizeiptr g_map_length = -1;
    rf::gl::GLbitfield g_map_access = 0;
    rf::gl::GLsizei g_draw_instances[4] = {};
    rf::gl::PFNGLMAPBUFFERRANGEPROC g_real_map = nullptr;
    rf::gl::PFNGLDRAWARRAYSINSTANCEDPROC g_real_draw = nullptr;
    rf::gl::PFNGLCLIENTWAITSYNCPROC g_real_wait = nullptr;
    rf::gl::PFNGLFENCESYNCPROC g_real_fence = nullptr;
    rf::gl::PFNGLBUFFERSUBDATAPROC g_real_sub = nullptr;
    rf::gl::PFNGLBUFFERDATAPROC g_real_data = nullptr;
    rf::gl::PFNGLDELETESYNCPROC g_real_delete_sync = nullptr;
    bool g_probe_on = false;

    void* RF_GL_TEST_API probe_map(rf::gl::GLenum target,
                                   rf::gl::GLintptr offset,
                                   rf::gl::GLsizeiptr length,
                                   rf::gl::GLbitfield access)
    {
        ++g_map_calls;
        g_map_offset = offset;
        g_map_length = length;
        g_map_access = access;
        return g_real_map(target, offset, length, access);
    }

    void RF_GL_TEST_API probe_draw(rf::gl::GLenum mode,
                                   rf::gl::GLint first,
                                   rf::gl::GLsizei count,
                                   rf::gl::GLsizei instance_count)
    {
        if (g_draw_calls < 4)
        {
            g_draw_instances[g_draw_calls] = instance_count;
        }

        ++g_draw_calls;
        g_real_draw(mode, first, count, instance_count);
    }

    rf::gl::GLenum RF_GL_TEST_API probe_wait(rf::gl::GLsync sync,
                                             rf::gl::GLbitfield flags,
                                             rf::gl::GLuint64 timeout)
    {
        ++g_wait_calls;
        return g_real_wait(sync, flags, timeout);
    }

    rf::gl::GLsync RF_GL_TEST_API probe_fence(rf::gl::GLenum condition, rf::gl::GLbitfield flags)
    {
        ++g_fence_calls;
        return g_real_fence(condition, flags);
    }

    void RF_GL_TEST_API probe_sub(rf::gl::GLenum target,
                                  rf::gl::GLintptr offset,
                                  rf::gl::GLsizeiptr size,
                                  const void* data)
    {
        ++g_sub_calls;
        g_real_sub(target, offset, size, data);
    }

    void RF_GL_TEST_API probe_data(rf::gl::GLenum target,
                                   rf::gl::GLsizeiptr size,
                                   const void* data,
                                   rf::gl::GLenum usage)
    {
        ++g_data_calls;
        g_real_data(target, size, data, usage);
    }

    void RF_GL_TEST_API probe_delete_sync(rf::gl::GLsync sync)
    {
        ++g_delete_sync_calls;
        g_real_delete_sync(sync);
    }

    struct DrawProbe
    {
        DrawProbe()
        {
            g_map_calls = 0;
            g_draw_calls = 0;
            g_wait_calls = 0;
            g_fence_calls = 0;
            g_sub_calls = 0;
            g_data_calls = 0;
            g_delete_sync_calls = 0;
            g_map_offset = -1;
            g_map_length = -1;
            g_map_access = 0;
            g_real_map = rf::gl::glMapBufferRange;
            g_real_draw = rf::gl::glDrawArraysInstanced;
            g_real_wait = rf::gl::glClientWaitSync;
            g_real_fence = rf::gl::glFenceSync;
            g_real_sub = rf::gl::glBufferSubData;
            g_real_data = rf::gl::glBufferData;
            g_real_delete_sync = rf::gl::glDeleteSync;
            rf::gl::glMapBufferRange = &probe_map;
            rf::gl::glDrawArraysInstanced = &probe_draw;
            rf::gl::glClientWaitSync = &probe_wait;
            rf::gl::glFenceSync = &probe_fence;
            rf::gl::glBufferSubData = &probe_sub;
            rf::gl::glBufferData = &probe_data;
            rf::gl::glDeleteSync = &probe_delete_sync;
            g_probe_on = true;
        }

        ~DrawProbe()
        {
            if (!g_probe_on)
            {
                return;
            }

            rf::gl::glMapBufferRange = g_real_map;
            rf::gl::glDrawArraysInstanced = g_real_draw;
            rf::gl::glClientWaitSync = g_real_wait;
            rf::gl::glFenceSync = g_real_fence;
            rf::gl::glBufferSubData = g_real_sub;
            rf::gl::glBufferData = g_real_data;
            rf::gl::glDeleteSync = g_real_delete_sync;
            g_probe_on = false;
        }

        DrawProbe(const DrawProbe&) = delete;
        DrawProbe& operator=(const DrawProbe&) = delete;
    };

    int g_trap_maps = 0;

    void* RF_GL_TEST_API trap_map(rf::gl::GLenum,
                                  rf::gl::GLintptr,
                                  rf::gl::GLsizeiptr,
                                  rf::gl::GLbitfield)
    {
        ++g_trap_maps;
        return nullptr;
    }

    struct MapTrap
    {
        rf::gl::PFNGLMAPBUFFERRANGEPROC saved;

        MapTrap()
        {
            g_trap_maps = 0;
            saved = rf::gl::glMapBufferRange;
            rf::gl::glMapBufferRange = &trap_map;
        }

        ~MapTrap()
        {
            rf::gl::glMapBufferRange = saved;
        }

        MapTrap(const MapTrap&) = delete;
        MapTrap& operator=(const MapTrap&) = delete;
    };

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

#if !defined(_WIN32)
    bool renderer_is_llvmpipe()
    {
        const auto* renderer = reinterpret_cast<const char*>(rf::gl::glGetString(k_renderer));
        return renderer != nullptr && std::strstr(renderer, "llvmpipe") != nullptr;
    }
#endif

    void expect_within_one(const std::vector<std::uint8_t>& got,
                           const std::vector<std::uint8_t>& reference)
    {
        ASSERT_EQ(got.size(), reference.size());

        for (std::size_t index = 0; index < got.size(); ++index)
        {
            const int delta = got[index] > reference[index]
                                  ? static_cast<int>(got[index] - reference[index])
                                  : static_cast<int>(reference[index] - got[index]);
            EXPECT_LE(delta, 1) << index;

            if (delta > 1)
            {
                return;
            }
        }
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
            return rf::gl::glCheckFramebufferStatus(k_framebuffer) == k_framebuffer_complete &&
                   rf::gl::glGetError() == 0;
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

    struct BatchScene
    {
        rf::core::SpriteInstance sprites[k_sprite_count]{};
        rf::core::SpritePosition positions[k_sprite_count]{};
        rf::core::SpriteSize sizes[k_sprite_count]{};
        rf::core::SpriteRotation rotations[k_sprite_count]{};
        rf::core::SpriteUv uvs[k_sprite_count]{};
        rf::core::SpriteColor colors[k_sprite_count]{};
        rf::core::SpriteBatchKey keys[k_sprite_count]{};
        rf::core::MaterialDesc materials[2]{};
        rf::core::Light light{};
        rf::core::GpuSpriteInstance instances[k_sprite_count]{};
        rf::core::DrawSpritesCommand draws[k_sprite_count]{};
        rf::core::RenderScene scene{};
        rf::core::CommandStream stream{};

        rf::core::EStatus build(rf::core::TextureHandle albedo,
                                rf::core::TextureHandle normal,
                                std::uint32_t material_count,
                                float first_r,
                                float first_g,
                                float first_b,
                                float second_r,
                                float second_g,
                                float second_b)
        {
            materials[0] = {};
            materials[0].albedo = albedo;
            materials[0].normal = normal;
            materials[0].blend = rf::core::EBlendMode::Opaque;
            materials[1] = materials[0];
            light = {};
            light.type = rf::core::ELightType::Directional;
            light.direction_y = -1.0f;
            light.color_r = 1.0f;
            light.color_g = 1.0f;
            light.color_b = 1.0f;
            light.intensity = 1.0f;

            for (std::uint32_t index = 0; index < k_sprite_count; ++index)
            {
                rf::core::SpriteInstance& sprite = sprites[index];
                sprite = {};
                sprite.x = static_cast<float>(index) + 0.5f - 4.0f;
                sprite.scale_x = 1.0f;
                sprite.scale_y = 1.0f;
                sprite.width = 0.9f;
                sprite.height = 0.9f;
                sprite.uv_rect[2] = 1.0f;
                sprite.uv_rect[3] = 1.0f;
                const bool second = material_count > 1 && index >= 4;
                sprite.color[0] = second ? second_r : first_r;
                sprite.color[1] = second ? second_g : first_g;
                sprite.color[2] = second ? second_b : first_b;
                sprite.color[3] = 1.0f;
                sprite.material = rf::core::MaterialHandle{second ? 1u : 0u, 1u};
                sprite.entity_index = index;
                sprite.entity_generation = 1;
            }

            scene = {};
            scene.camera.half_extent_y = 0.5f;
            scene.camera.aspect = 8.0f;
            scene.camera.viewport_width = k_sprite_count;
            scene.camera.viewport_height = 1;
            scene.positions = positions;
            scene.sizes = sizes;
            scene.rotations = rotations;
            scene.uvs = uvs;
            scene.colors = colors;
            scene.batch_keys = keys;
            scene.sprite_capacity = k_sprite_count;
            EXPECT_EQ(rf::core::fill_sprites(scene, sprites, k_sprite_count),
                      rf::core::EStatus::Ok);
            scene.materials = materials;
            scene.material_count = material_count;
            scene.material_capacity = 2;
            scene.lights = &light;
            scene.light_count = 1;
            scene.light_capacity = 1;
            stream = {};
            stream.draws = draws;
            stream.draw_capacity = k_sprite_count;
            stream.instances = instances;
            stream.instance_capacity = k_sprite_count;
            stream.materials = materials;
            stream.material_count = material_count;
            rf::core::BuildDesc desc{};
            desc.thread_count = 1;
            return rf::core::build_commands(scene, desc, stream);
        }
    };

    rf::core::EStatus make_texture(rf::gl::GlDevice& device,
                                   rf::core::ETextureFormat format,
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
        const rf::core::EStatus created = device.create_texture(desc, out);

        if (created != rf::core::EStatus::Ok)
        {
            return created;
        }

        const std::uint8_t pixels[4] = {red, green, blue, alpha};
        rf::core::TextureUpload upload{};
        upload.pixels = pixels;
        upload.width = 1;
        upload.height = 1;
        upload.stride_bytes = 4;
        return device.upload_texture(out, upload);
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

    void expect_upload(std::uint32_t instance_count,
                       std::uint32_t draw_count,
                       int data_calls,
                       int wait_calls)
    {
        const rf::gl::GLsizeiptr bytes = static_cast<rf::gl::GLsizeiptr>(
            static_cast<std::uint64_t>(instance_count) * k_instance_stride);
        EXPECT_EQ(g_map_calls, 1);
        EXPECT_EQ(g_map_offset, 0);
        EXPECT_EQ(g_map_length, bytes);
        EXPECT_EQ(g_map_access, k_map_access);
        EXPECT_EQ(g_fence_calls, 1);
        EXPECT_EQ(g_wait_calls, wait_calls);
        EXPECT_EQ(g_delete_sync_calls, wait_calls);
        EXPECT_EQ(g_sub_calls, 0);
        EXPECT_EQ(g_data_calls, data_calls);
        EXPECT_EQ(g_draw_calls, static_cast<int>(draw_count));
    }
} // namespace

#undef RF_GL_TEST_API

TEST(InstancedSubmit, over_ring_capacity_does_not_map)
{
    rf::gl::GlDevice device;
    rf::gl::GlDeviceDesc desc{};
    desc.frames_in_flight = 2;
    desc.instance_capacity = k_sprite_count;
    ASSERT_EQ(device.init(desc), rf::core::EStatus::Ok);
    ASSERT_EQ(device.begin_frame(0), rf::core::EStatus::Ok);

    rf::core::GpuSpriteInstance instances[k_sprite_count + 1] = {};

    for (rf::core::GpuSpriteInstance& instance : instances)
    {
        instance.normal_scale = 1.0f;
    }

    rf::core::DrawSpritesCommand draw{};
    draw.material = rf::core::MaterialHandle{0, 1};
    draw.pipeline = rf::core::PipelineHandle{0, 1};
    draw.instance_count = k_sprite_count + 1;
    rf::core::MaterialDesc material{};
    material.normal = rf::core::TextureHandle{0, 1};
    rf::core::CommandStream stream{};
    stream.draws = &draw;
    stream.draw_count = 1;
    stream.instances = instances;
    stream.instance_count = k_sprite_count + 1;
    stream.viewport_width = 1;
    stream.viewport_height = 1;
    stream.camera.clip[15] = 1.0f;
    stream.materials = &material;
    stream.material_count = 1;
    const std::uint64_t hash = stream.command_hash();
    MapTrap trap;
    EXPECT_EQ(device.submit(stream), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(g_trap_maps, 0);
    EXPECT_EQ(stream.command_hash(), hash);
}

TEST(InstancedSubmit, exact_capacity_passes_the_capacity_check)
{
    rf::gl::GlDevice device;
    rf::gl::GlDeviceDesc desc{};
    desc.frames_in_flight = 1;
    desc.instance_capacity = k_sprite_count;
    ASSERT_EQ(device.init(desc), rf::core::EStatus::Ok);
    ASSERT_EQ(device.begin_frame(0), rf::core::EStatus::Ok);

    rf::core::GpuSpriteInstance instances[k_sprite_count] = {};

    for (rf::core::GpuSpriteInstance& instance : instances)
    {
        instance.normal_scale = 1.0f;
    }

    rf::core::DrawSpritesCommand draw{};
    draw.material = rf::core::MaterialHandle{0, 1};
    draw.pipeline = rf::core::PipelineHandle{0, 1};
    draw.instance_count = k_sprite_count;
    rf::core::MaterialDesc material{};
    material.normal = rf::core::TextureHandle{0, 1};
    rf::core::CommandStream stream{};
    stream.draws = &draw;
    stream.draw_count = 1;
    stream.instances = instances;
    stream.instance_count = k_sprite_count;
    stream.viewport_width = 1;
    stream.viewport_height = 1;
    stream.camera.clip[15] = 1.0f;
    stream.materials = &material;
    stream.material_count = 1;
    EXPECT_EQ(device.submit(stream), rf::core::EStatus::StaleHandle);
}

TEST(InstancedSubmit, empty_draw_past_the_instance_prefix_is_invalid)
{
    rf::gl::GlDevice device;
    rf::gl::GlDeviceDesc desc{};
    desc.frames_in_flight = 1;
    desc.instance_capacity = 1;
    ASSERT_EQ(device.init(desc), rf::core::EStatus::Ok);
    ASSERT_EQ(device.begin_frame(0), rf::core::EStatus::Ok);
    rf::core::DrawSpritesCommand draw{};
    draw.first_instance = 1;
    draw.material = rf::core::MaterialHandle{0, 1};
    draw.pipeline = rf::core::PipelineHandle{0, 1};
    rf::core::MaterialDesc material{};
    material.normal = rf::core::TextureHandle{0, 1};
    rf::core::CommandStream stream{};
    stream.draws = &draw;
    stream.draw_count = 1;
    stream.viewport_width = 1;
    stream.viewport_height = 1;
    stream.camera.clip[15] = 1.0f;
    stream.materials = &material;
    stream.material_count = 1;
    EXPECT_EQ(device.submit(stream), rf::core::EStatus::InvalidArgument);
}

class InstancedGpu : public testing::Test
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
        desc.offscreen_width = 64;
        desc.offscreen_height = 64;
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
        device_desc.instance_capacity = k_sprite_count;
        device_desc.texture_capacity = 4;
        device_desc.buffer_capacity = 1;
        device_desc.pipeline_capacity = 2;
        ASSERT_EQ(device_.init(device_desc), rf::core::EStatus::Ok);
        ASSERT_EQ(make_texture(device_,
                               rf::core::ETextureFormat::Rgba8Unorm,
                               255,
                               255,
                               255,
                               255,
                               albedo_),
                  rf::core::EStatus::Ok);
        ASSERT_EQ(make_texture(device_,
                               rf::core::ETextureFormat::Rgba8Normal,
                               128,
                               255,
                               128,
                               255,
                               normal_),
                  rf::core::EStatus::Ok);
        rf::core::PipelineDesc pipeline{};
        pipeline.blend = rf::core::EBlendMode::Opaque;
        ASSERT_EQ(device_.create_pipeline(pipeline, opaque_), rf::core::EStatus::Ok);
        ASSERT_EQ(device_.begin_frame(0), rf::core::EStatus::Ok);
    }

    void TearDown() override
    {
        context_.destroy();
    }

    // The reference is this driver's own one-sprite submits, so the images
    // are the same shader. One unorm8 level covers a rounding difference
    // between the instanced draw and those submits.
    void expect_matches_reference(const rf::core::CommandStream& batched,
                                  const std::vector<std::uint8_t>& image)
    {
        std::vector<std::uint8_t> reference(image.size(), 0);

        for (std::uint32_t index = 0; index < batched.instance_count; ++index)
        {
            rf::core::DrawSpritesCommand draw{};
            draw.instance_count = 1;

            for (std::uint32_t draw_index = 0; draw_index < batched.draw_count; ++draw_index)
            {
                const rf::core::DrawSpritesCommand& batch = batched.draws[draw_index];

                if (index >= batch.first_instance &&
                    index - batch.first_instance < batch.instance_count)
                {
                    draw.material = batch.material;
                    draw.pipeline = batch.pipeline;
                }
            }

            rf::core::CommandStream solo{};
            solo.clear_r = batched.clear_r;
            solo.clear_g = batched.clear_g;
            solo.clear_b = batched.clear_b;
            solo.clear_a = batched.clear_a;
            solo.camera = batched.camera;
            solo.viewport_x = batched.viewport_x;
            solo.viewport_y = batched.viewport_y;
            solo.viewport_width = batched.viewport_width;
            solo.viewport_height = batched.viewport_height;
            solo.draws = &draw;
            solo.draw_count = 1;
            solo.instances = &batched.instances[index];
            solo.instance_count = 1;
            solo.materials = batched.materials;
            solo.material_count = batched.material_count;
            solo.lights = batched.lights;
            solo.light_count = batched.light_count;
            ASSERT_EQ(device_.submit(solo), rf::core::EStatus::Ok);
            std::vector<std::uint8_t> pixels;
            ASSERT_TRUE(read_pixels(k_sprite_count, 1, pixels));
            const int pixel =
                static_cast<int>(std::lround(batched.instances[index].world_tx + 3.5f));
            ASSERT_GE(pixel, 0);
            ASSERT_LT(pixel, static_cast<int>(k_sprite_count));
            const std::size_t offset = static_cast<std::size_t>(pixel) * 4;
            std::memcpy(reference.data() + offset, pixels.data() + offset, 4);
        }

        expect_within_one(image, reference);
    }

    rf::platform::GlContext context_;
    rf::gl::GlDevice device_;
    rf::core::TextureHandle albedo_{};
    rf::core::TextureHandle normal_{};
    rf::core::PipelineHandle opaque_{};
};

TEST_F(InstancedGpu, two_materials_are_two_instanced_draws)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(k_sprite_count, 1));
    BatchScene scene;
    ASSERT_EQ(scene.build(albedo_, normal_, 2, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f),
              rf::core::EStatus::Ok);
    ASSERT_EQ(scene.stream.draw_count, 2u);
    ASSERT_EQ(scene.stream.instance_count, k_sprite_count);
    ASSERT_EQ(scene.stream.stats.batch_count, 2u);
    EXPECT_EQ(scene.draws[0].instance_count, 4u);
    EXPECT_EQ(scene.draws[0].first_instance, 0u);
    EXPECT_EQ(scene.draws[1].instance_count, 4u);
    EXPECT_EQ(scene.draws[1].first_instance, 4u);
    const std::uint64_t hash = scene.stream.command_hash();
    const rf::core::CommandStream before = scene.stream;

    {
        DrawProbe probe;
        ASSERT_EQ(device_.submit(scene.stream), rf::core::EStatus::Ok);
        expect_upload(k_sprite_count, 2, 1, 0);
        EXPECT_EQ(g_draw_instances[0], 4);
        EXPECT_EQ(g_draw_instances[1], 4);
    }

    EXPECT_EQ(std::memcmp(&before, &scene.stream, sizeof(before)), 0);
    EXPECT_EQ(scene.stream.command_hash(), hash);
    EXPECT_EQ(rf::gl::glGetError(), 0u);
    std::vector<std::uint8_t> image;
    ASSERT_TRUE(read_pixels(k_sprite_count, 1, image));
    expect_matches_reference(scene.stream, image);
}

TEST_F(InstancedGpu, one_batch_draws_every_sprite_once)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(k_sprite_count, 1));
    BatchScene scene;
    ASSERT_EQ(scene.build(albedo_, normal_, 1, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f),
              rf::core::EStatus::Ok);
    ASSERT_EQ(scene.stream.draw_count, 1u);
    ASSERT_EQ(scene.stream.stats.batch_count, 1u);
    ASSERT_EQ(scene.draws[0].instance_count, k_sprite_count);
    const std::uint64_t hash = scene.stream.command_hash();

    {
        DrawProbe probe;
        ASSERT_EQ(device_.submit(scene.stream), rf::core::EStatus::Ok);
        expect_upload(k_sprite_count, scene.stream.draw_count, 1, 0);
        EXPECT_EQ(g_draw_instances[0], static_cast<rf::gl::GLsizei>(k_sprite_count));
    }

    EXPECT_EQ(scene.stream.command_hash(), hash);
    std::vector<std::uint8_t> image;
    ASSERT_TRUE(read_pixels(k_sprite_count, 1, image));
    expect_matches_reference(scene.stream, image);
}

TEST_F(InstancedGpu, empty_batch_issues_no_draw)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(k_sprite_count, 1));
    BatchScene scene;
    ASSERT_EQ(scene.build(albedo_, normal_, 2, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f),
              rf::core::EStatus::Ok);
    rf::core::DrawSpritesCommand draws[3] = {};
    draws[0] = scene.draws[0];
    draws[1] = scene.draws[0];
    draws[1].instance_count = 0;
    draws[2] = scene.draws[1];
    scene.stream.draws = draws;
    scene.stream.draw_count = 3;
    const std::uint64_t hash = scene.stream.command_hash();

    {
        DrawProbe probe;
        ASSERT_EQ(device_.submit(scene.stream), rf::core::EStatus::Ok);
        expect_upload(k_sprite_count, 2, 1, 0);
    }

    EXPECT_EQ(scene.stream.command_hash(), hash);
    std::vector<std::uint8_t> image;
    ASSERT_TRUE(read_pixels(k_sprite_count, 1, image));

    rf::gl::GlDevice empty_ring;
    rf::gl::GlDeviceDesc desc{};
    desc.frames_in_flight = 1;
    desc.instance_capacity = 0;
    desc.texture_capacity = 2;
    desc.pipeline_capacity = 1;
    ASSERT_EQ(empty_ring.init(desc), rf::core::EStatus::Ok);
    rf::core::TextureHandle normal{};
    ASSERT_EQ(
        make_texture(empty_ring, rf::core::ETextureFormat::Rgba8Normal, 128, 255, 128, 255, normal),
        rf::core::EStatus::Ok);
    rf::core::PipelineHandle pipeline{};
    rf::core::PipelineDesc pipeline_desc{};
    pipeline_desc.blend = rf::core::EBlendMode::Opaque;
    ASSERT_EQ(empty_ring.create_pipeline(pipeline_desc, pipeline), rf::core::EStatus::Ok);
    rf::core::MaterialDesc material{};
    material.normal = normal;
    material.blend = rf::core::EBlendMode::Opaque;
    rf::core::DrawSpritesCommand empty{};
    empty.material = rf::core::MaterialHandle{0, 1};
    empty.pipeline = pipeline;
    rf::core::CommandStream stream{};
    stream.draws = &empty;
    stream.draw_count = 1;
    stream.viewport_width = 1;
    stream.viewport_height = 1;
    stream.camera.clip[15] = 1.0f;
    stream.materials = &material;
    stream.material_count = 1;
    EXPECT_EQ(empty_ring.submit(stream), rf::core::EStatus::InvalidArgument);
    ASSERT_EQ(empty_ring.begin_frame(0), rf::core::EStatus::Ok);

    {
        DrawProbe probe;
        ASSERT_EQ(empty_ring.submit(stream), rf::core::EStatus::Ok);
        EXPECT_EQ(g_map_calls, 0);
        EXPECT_EQ(g_draw_calls, 0);
        EXPECT_EQ(g_sub_calls, 0);
        EXPECT_EQ(g_fence_calls, 0);
    }

    expect_matches_reference(scene.stream, image);
}

TEST_F(InstancedGpu, ring_wrap_reuses_a_fenced_segment)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(k_sprite_count, 1));
    BatchScene red;
    ASSERT_EQ(red.build(albedo_, normal_, 1, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
              rf::core::EStatus::Ok);
    ASSERT_EQ(device_.submit(red.stream), rf::core::EStatus::Ok);
    ASSERT_EQ(device_.begin_frame(1), rf::core::EStatus::Ok);
    BatchScene green;
    ASSERT_EQ(green.build(albedo_, normal_, 1, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f),
              rf::core::EStatus::Ok);
    ASSERT_EQ(device_.submit(green.stream), rf::core::EStatus::Ok);
    EXPECT_EQ(device_.begin_frame(2), rf::core::EStatus::OutOfCapacity);
    ASSERT_EQ(device_.end_frame(0), rf::core::EStatus::Ok);
    ASSERT_EQ(device_.begin_frame(2), rf::core::EStatus::Ok);
    BatchScene blue;
    ASSERT_EQ(blue.build(albedo_, normal_, 1, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f),
              rf::core::EStatus::Ok);
    const std::uint64_t hash = blue.stream.command_hash();

    {
        DrawProbe probe;
        ASSERT_EQ(device_.submit(blue.stream), rf::core::EStatus::Ok);
        expect_upload(k_sprite_count, 1, 1, 0);
        EXPECT_EQ(g_draw_instances[0], static_cast<rf::gl::GLsizei>(k_sprite_count));
    }

    {
        DrawProbe probe;
        ASSERT_EQ(device_.submit(blue.stream), rf::core::EStatus::Ok);
        expect_upload(k_sprite_count, 1, 0, 1);
    }

    EXPECT_EQ(blue.stream.command_hash(), hash);
    std::vector<std::uint8_t> image;
    ASSERT_TRUE(read_pixels(k_sprite_count, 1, image));
    expect_matches_reference(blue.stream, image);
}

TEST_F(InstancedGpu, second_submit_uses_the_next_segment)
{
    ColorTarget target;
    ASSERT_TRUE(target.bind(k_sprite_count, 1));
    BatchScene red;
    ASSERT_EQ(red.build(albedo_, normal_, 1, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
              rf::core::EStatus::Ok);
    ASSERT_EQ(device_.submit(red.stream), rf::core::EStatus::Ok);
    BatchScene green;
    ASSERT_EQ(green.build(albedo_, normal_, 1, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f),
              rf::core::EStatus::Ok);

    {
        DrawProbe probe;
        ASSERT_EQ(device_.submit(green.stream), rf::core::EStatus::Ok);
        expect_upload(k_sprite_count, 1, 1, 0);
    }

    std::vector<std::uint8_t> image;
    ASSERT_TRUE(read_pixels(k_sprite_count, 1, image));
    expect_matches_reference(green.stream, image);
}
