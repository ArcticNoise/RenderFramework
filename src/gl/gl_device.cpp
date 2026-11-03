#include "generated/gl_functions.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <rf/core/EBlendMode.hpp>
#include <rf/core/EBufferUse.hpp>
#include <rf/core/EStatus.hpp>
#include <rf/core/ETextureFormat.hpp>
#include <rf/core/buffer_desc.hpp>
#include <rf/core/buffer_handle.hpp>
#include <rf/core/command_stream.hpp>
#include <rf/core/frame_ring_desc.hpp>
#include <rf/core/pipeline_desc.hpp>
#include <rf/core/pipeline_handle.hpp>
#include <rf/core/texture_desc.hpp>
#include <rf/core/texture_handle.hpp>
#include <rf/core/texture_upload.hpp>
#include <rf/gl/gl_device.hpp>
#include <rf/gl/gl_device_desc.hpp>

namespace
{
    constexpr rf::gl::GLenum k_texture_2d = 0x0DE1;
    constexpr rf::gl::GLenum k_texture_binding_2d = 0x8069;
    constexpr rf::gl::GLenum k_rgba = 0x1908;
    constexpr rf::gl::GLenum k_unsigned_byte = 0x1401;
    constexpr rf::gl::GLenum k_rgba8 = 0x8058;
    constexpr rf::gl::GLenum k_srgb8_alpha8 = 0x8C43;
    constexpr rf::gl::GLenum k_texture_min_filter = 0x2801;
    constexpr rf::gl::GLenum k_texture_mag_filter = 0x2800;
    constexpr rf::gl::GLenum k_texture_wrap_s = 0x2802;
    constexpr rf::gl::GLenum k_texture_wrap_t = 0x2803;
    constexpr rf::gl::GLenum k_nearest = 0x2600;
    constexpr rf::gl::GLenum k_clamp_to_edge = 0x812F;
    constexpr rf::gl::GLenum k_array_buffer = 0x8892;
    constexpr rf::gl::GLenum k_element_array_buffer = 0x8893;
    constexpr rf::gl::GLenum k_uniform_buffer = 0x8A11;
    constexpr rf::gl::GLenum k_array_buffer_binding = 0x8894;
    constexpr rf::gl::GLenum k_element_array_buffer_binding = 0x8895;
    constexpr rf::gl::GLenum k_uniform_buffer_binding = 0x8A28;
    constexpr rf::gl::GLenum k_dynamic_draw = 0x88E8;
    constexpr rf::gl::GLenum k_vertex_shader = 0x8B31;
    constexpr rf::gl::GLenum k_fragment_shader = 0x8B30;
    constexpr rf::gl::GLenum k_compile_status = 0x8B81;
    constexpr rf::gl::GLenum k_link_status = 0x8B82;
    constexpr rf::gl::GLenum k_max_texture_size = 0x0D33;
    constexpr rf::gl::GLenum k_unpack_alignment = 0x0CF5;
    constexpr rf::gl::GLenum k_unpack_row_length = 0x0CF2;
    constexpr rf::gl::GLbitfield k_color_buffer_bit = 0x00004000;
    constexpr rf::gl::GLenum k_scissor_test = 0x0C11;
    constexpr rf::gl::GLenum k_dither = 0x0BD0;
    constexpr rf::gl::GLenum k_framebuffer_srgb = 0x8DB9;
    constexpr rf::gl::GLenum k_color_writemask = 0x0C23;
    constexpr rf::gl::GLenum k_draw_framebuffer_binding = 0x8CA6;
    constexpr rf::gl::GLenum k_doublebuffer = 0x0C32;
    constexpr rf::gl::GLenum k_front = 0x0404;
    constexpr rf::gl::GLenum k_back = 0x0405;
    constexpr rf::gl::GLenum k_color_attachment0 = 0x8CE0;
    constexpr rf::gl::GLint k_gl_true = 1;

    constexpr const char* k_builtin_vertex = "#version 410 core\n"
                                             "void main()\n"
                                             "{\n"
                                             "    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);\n"
                                             "}\n";

    constexpr const char* k_builtin_fragment = "#version 410 core\n"
                                               "layout(location = 0) out vec4 rf_color;\n"
                                               "void main()\n"
                                               "{\n"
                                               "    rf_color = vec4(1.0, 1.0, 1.0, 1.0);\n"
                                               "}\n";

    void bump_generation(std::uint32_t& generation)
    {
        ++generation;

        if (generation == 0)
        {
            generation = 1;
        }
    }

    bool take_errors()
    {
        if (rf::gl::glGetError == nullptr)
        {
            return false;
        }

        bool failed = false;

        for (;;)
        {
            const rf::gl::GLenum error = rf::gl::glGetError();

            if (error == 0)
            {
                break;
            }

            failed = true;
        }

        return failed;
    }

    bool texture_procs()
    {
        return rf::gl::glGenTextures != nullptr && rf::gl::glDeleteTextures != nullptr &&
               rf::gl::glBindTexture != nullptr && rf::gl::glTexParameteri != nullptr &&
               rf::gl::glTexImage2D != nullptr && rf::gl::glGetIntegerv != nullptr &&
               rf::gl::glGetError != nullptr;
    }

    bool upload_procs()
    {
        return texture_procs() && rf::gl::glTexSubImage2D != nullptr &&
               rf::gl::glPixelStorei != nullptr;
    }

    bool buffer_procs()
    {
        return rf::gl::glGenBuffers != nullptr && rf::gl::glDeleteBuffers != nullptr &&
               rf::gl::glBindBuffer != nullptr && rf::gl::glBufferData != nullptr &&
               rf::gl::glBufferSubData != nullptr && rf::gl::glGetIntegerv != nullptr &&
               rf::gl::glGetError != nullptr;
    }

    bool pipeline_procs()
    {
        return rf::gl::glCreateShader != nullptr && rf::gl::glDeleteShader != nullptr &&
               rf::gl::glShaderSource != nullptr && rf::gl::glCompileShader != nullptr &&
               rf::gl::glGetShaderiv != nullptr && rf::gl::glCreateProgram != nullptr &&
               rf::gl::glDeleteProgram != nullptr && rf::gl::glAttachShader != nullptr &&
               rf::gl::glDetachShader != nullptr && rf::gl::glLinkProgram != nullptr &&
               rf::gl::glGetProgramiv != nullptr && rf::gl::glGetError != nullptr;
    }

    bool texture_internal(rf::core::ETextureFormat format, rf::gl::GLenum& internal)
    {
        if (format == rf::core::ETextureFormat::Rgba8Unorm ||
            format == rf::core::ETextureFormat::Rgba8Normal)
        {
            internal = k_rgba8;
            return true;
        }

        if (format == rf::core::ETextureFormat::Rgba8Srgb)
        {
            internal = k_srgb8_alpha8;
            return true;
        }

        return false;
    }

    bool buffer_target(rf::core::EBufferUse use, rf::gl::GLenum& target, rf::gl::GLenum& binding)
    {
        if (use == rf::core::EBufferUse::Vertex)
        {
            target = k_array_buffer;
            binding = k_array_buffer_binding;
            return true;
        }

        if (use == rf::core::EBufferUse::Index)
        {
            target = k_element_array_buffer;
            binding = k_element_array_buffer_binding;
            return true;
        }

        if (use == rf::core::EBufferUse::Uniform)
        {
            target = k_uniform_buffer;
            binding = k_uniform_buffer_binding;
            return true;
        }

        return false;
    }

    bool named_blend(rf::core::EBlendMode blend)
    {
        return blend == rf::core::EBlendMode::Opaque || blend == rf::core::EBlendMode::Alpha ||
               blend == rf::core::EBlendMode::Premultiplied;
    }

    void delete_shader(rf::gl::GLuint shader)
    {
        if (shader != 0 && rf::gl::glDeleteShader != nullptr)
        {
            rf::gl::glDeleteShader(shader);
        }
    }

    rf::core::EStatus compile_shader(rf::gl::GLenum type,
                                     const char* source,
                                     rf::gl::GLuint& shader)
    {
        shader = 0;
        const rf::gl::GLuint created = rf::gl::glCreateShader(type);

        if (created == 0 || take_errors())
        {
            delete_shader(created);
            take_errors();
            return rf::core::EStatus::BackendFailure;
        }

        rf::gl::glShaderSource(created, 1, &source, nullptr);
        rf::gl::glCompileShader(created);
        rf::gl::GLint compiled = 0;
        rf::gl::glGetShaderiv(created, k_compile_status, &compiled);

        if (compiled != k_gl_true || take_errors())
        {
            delete_shader(created);
            take_errors();
            return rf::core::EStatus::BackendFailure;
        }

        shader = created;
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus link_program(const char* vertex,
                                   const char* fragment,
                                   rf::gl::GLuint& program)
    {
        program = 0;
        rf::gl::GLuint vertex_shader = 0;
        const rf::core::EStatus vertex_status =
            compile_shader(k_vertex_shader, vertex, vertex_shader);

        if (vertex_status != rf::core::EStatus::Ok)
        {
            return vertex_status;
        }

        rf::gl::GLuint fragment_shader = 0;
        const rf::core::EStatus fragment_status =
            compile_shader(k_fragment_shader, fragment, fragment_shader);

        if (fragment_status != rf::core::EStatus::Ok)
        {
            delete_shader(vertex_shader);
            take_errors();
            return fragment_status;
        }

        const rf::gl::GLuint created = rf::gl::glCreateProgram();

        if (created == 0 || take_errors())
        {
            if (created != 0 && rf::gl::glDeleteProgram != nullptr)
            {
                rf::gl::glDeleteProgram(created);
            }

            delete_shader(vertex_shader);
            delete_shader(fragment_shader);
            take_errors();
            return rf::core::EStatus::BackendFailure;
        }

        rf::gl::glAttachShader(created, vertex_shader);
        rf::gl::glAttachShader(created, fragment_shader);
        rf::gl::glLinkProgram(created);
        rf::gl::GLint linked = 0;
        rf::gl::glGetProgramiv(created, k_link_status, &linked);
        rf::gl::glDetachShader(created, vertex_shader);
        rf::gl::glDetachShader(created, fragment_shader);
        delete_shader(vertex_shader);
        delete_shader(fragment_shader);

        if (linked != k_gl_true || take_errors())
        {
            rf::gl::glDeleteProgram(created);
            take_errors();
            return rf::core::EStatus::BackendFailure;
        }

        program = created;
        return rf::core::EStatus::Ok;
    }
} // namespace

namespace rf::gl
{
    struct GlDevice::TextureSlot
    {
        std::uint32_t generation;
        std::uint32_t name;
        std::uint32_t width;
        std::uint32_t height;
        std::uint8_t format;
        std::uint8_t live;
    };

    struct GlDevice::BufferSlot
    {
        std::uint32_t generation;
        std::uint32_t name;
        std::uint32_t size_bytes;
        std::uint8_t use;
        std::uint8_t live;
    };

    struct GlDevice::PipelineSlot
    {
        std::uint32_t generation;
        std::uint32_t name;
        std::uint8_t blend;
        std::uint8_t live;
    };

    struct GlDevice::PendingGpu
    {
        std::uint32_t index;
        std::uint32_t generation;
        std::uint32_t name;
        std::uint8_t kind;
    };
} // namespace rf::gl

namespace
{
    template <typename Slot>
    bool alloc_table(std::uint32_t capacity, Slot** slots, std::uint32_t** free_indices)
    {
        *slots = nullptr;
        *free_indices = nullptr;

        if (capacity == 0)
        {
            return true;
        }

        if (sizeof(Slot) > (SIZE_MAX / static_cast<std::size_t>(capacity)))
        {
            return false;
        }

        void* slot_memory = std::malloc(sizeof(Slot) * static_cast<std::size_t>(capacity));
        void* free_memory = std::malloc(sizeof(std::uint32_t) * static_cast<std::size_t>(capacity));

        if (slot_memory == nullptr || free_memory == nullptr)
        {
            std::free(slot_memory);
            std::free(free_memory);
            return false;
        }

        std::memset(slot_memory, 0, sizeof(Slot) * static_cast<std::size_t>(capacity));
        Slot* typed = static_cast<Slot*>(slot_memory);

        for (std::uint32_t i = 0; i < capacity; ++i)
        {
            typed[i].generation = 1;
        }

        *slots = typed;
        *free_indices = static_cast<std::uint32_t*>(free_memory);
        return true;
    }

    struct TextureBind
    {
        rf::gl::GLint previous = 0;

        TextureBind()
        {
            rf::gl::glGetIntegerv(k_texture_binding_2d, &previous);
        }

        ~TextureBind()
        {
            rf::gl::glBindTexture(k_texture_2d, static_cast<rf::gl::GLuint>(previous));
        }

        TextureBind(const TextureBind&) = delete;
        TextureBind& operator=(const TextureBind&) = delete;
    };

    struct BufferBind
    {
        rf::gl::GLenum target = 0;
        rf::gl::GLint previous = 0;

        BufferBind(rf::gl::GLenum target_in, rf::gl::GLenum binding_in)
            : target(target_in)
        {
            rf::gl::glGetIntegerv(binding_in, &previous);
        }

        ~BufferBind()
        {
            rf::gl::glBindBuffer(target, static_cast<rf::gl::GLuint>(previous));
        }

        BufferBind(const BufferBind&) = delete;
        BufferBind& operator=(const BufferBind&) = delete;
    };

    struct PixelStore
    {
        rf::gl::GLint alignment = 4;
        rf::gl::GLint row_length = 0;

        PixelStore()
        {
            rf::gl::glGetIntegerv(k_unpack_alignment, &alignment);
            rf::gl::glGetIntegerv(k_unpack_row_length, &row_length);
        }

        ~PixelStore()
        {
            rf::gl::glPixelStorei(k_unpack_alignment, alignment);
            rf::gl::glPixelStorei(k_unpack_row_length, row_length);
        }

        PixelStore(const PixelStore&) = delete;
        PixelStore& operator=(const PixelStore&) = delete;
    };

    bool finite_channel(float value)
    {
        const float inf = std::numeric_limits<float>::infinity();
        return value == value && value != inf && value != -inf;
    }

    bool clear_procs()
    {
        return rf::gl::glGetError != nullptr && rf::gl::glClear != nullptr &&
               rf::gl::glClearColor != nullptr && rf::gl::glIsEnabled != nullptr &&
               rf::gl::glEnable != nullptr && rf::gl::glDisable != nullptr &&
               rf::gl::glColorMask != nullptr && rf::gl::glGetBooleanv != nullptr &&
               rf::gl::glGetIntegerv != nullptr && rf::gl::glDrawBuffer != nullptr &&
               rf::gl::glReadBuffer != nullptr;
    }

    struct ClearMask
    {
        rf::gl::GLboolean scissor = 0;
        rf::gl::GLboolean dither = 0;
        rf::gl::GLboolean srgb = 0;
        rf::gl::GLboolean color[4] = {};
        bool queried = false;
    };

    void set_cap(rf::gl::GLenum cap, rf::gl::GLboolean enabled)
    {
        if (enabled != 0)
        {
            rf::gl::glEnable(cap);
        }
        else
        {
            rf::gl::glDisable(cap);
        }
    }

    bool begin_clear(ClearMask& saved)
    {
        saved.scissor = rf::gl::glIsEnabled(k_scissor_test);
        saved.dither = rf::gl::glIsEnabled(k_dither);
        saved.srgb = rf::gl::glIsEnabled(k_framebuffer_srgb);
        rf::gl::glGetBooleanv(k_color_writemask, saved.color);

        if (take_errors())
        {
            return false;
        }

        saved.queried = true;
        rf::gl::glDisable(k_scissor_test);
        rf::gl::glDisable(k_dither);
        rf::gl::glDisable(k_framebuffer_srgb);
        rf::gl::glColorMask(1, 1, 1, 1);
        return !take_errors();
    }

    void end_clear(const ClearMask& saved)
    {
        if (!saved.queried)
        {
            return;
        }

        set_cap(k_scissor_test, saved.scissor);
        set_cap(k_dither, saved.dither);
        set_cap(k_framebuffer_srgb, saved.srgb);
        rf::gl::glColorMask(saved.color[0], saved.color[1], saved.color[2], saved.color[3]);
    }

    bool aim_clear_buffer()
    {
        rf::gl::GLint draw_fbo = 0;
        rf::gl::glGetIntegerv(k_draw_framebuffer_binding, &draw_fbo);

        if (take_errors())
        {
            return false;
        }

        rf::gl::GLenum buffer = k_color_attachment0;

        if (draw_fbo == 0)
        {
            rf::gl::GLboolean double_buffer = 0;
            rf::gl::glGetBooleanv(k_doublebuffer, &double_buffer);

            if (take_errors())
            {
                return false;
            }

            buffer = double_buffer != 0 ? k_back : k_front;
        }

        rf::gl::glDrawBuffer(buffer);
        rf::gl::glReadBuffer(buffer);
        return !take_errors();
    }
} // namespace

namespace rf::gl
{
    GlDevice::GlDevice() = default;

    GlDevice::~GlDevice()
    {
        bool touched = false;

        if (textures_ != nullptr)
        {
            for (std::uint32_t i = 0; i < texture_capacity_; ++i)
            {
                if (textures_[i].live != 0)
                {
                    touched = delete_gpu(k_kind_texture, textures_[i].name) || touched;
                }
            }
        }

        if (buffers_ != nullptr)
        {
            for (std::uint32_t i = 0; i < buffer_capacity_; ++i)
            {
                if (buffers_[i].live != 0)
                {
                    touched = delete_gpu(k_kind_buffer, buffers_[i].name) || touched;
                }
            }
        }

        if (pipelines_ != nullptr)
        {
            for (std::uint32_t i = 0; i < pipeline_capacity_; ++i)
            {
                if (pipelines_[i].live != 0)
                {
                    touched = delete_gpu(k_kind_pipeline, pipelines_[i].name) || touched;
                }
            }
        }

        if (pending_ != nullptr)
        {
            for (std::uint32_t i = 0; i < pending_count_; ++i)
            {
                touched = delete_gpu(pending_[i].kind, pending_[i].name) || touched;
            }
        }

        if (touched)
        {
            take_errors();
        }

        std::free(textures_);
        std::free(texture_free_);
        std::free(buffers_);
        std::free(buffer_free_);
        std::free(pipelines_);
        std::free(pipeline_free_);
        std::free(pending_);
        textures_ = nullptr;
        texture_free_ = nullptr;
        buffers_ = nullptr;
        buffer_free_ = nullptr;
        pipelines_ = nullptr;
        pipeline_free_ = nullptr;
        pending_ = nullptr;
    }

    rf::core::EStatus GlDevice::init(const GlDeviceDesc& desc)
    {
        constexpr std::uint32_t k_frames_max = 4;

        if (desc.frames_in_flight == 0 || desc.frames_in_flight > k_frames_max)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (desc.frames_in_flight > 1 &&
            desc.instance_capacity >
                (std::numeric_limits<std::uint32_t>::max() / (desc.frames_in_flight - 1)))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        TextureSlot* textures = nullptr;
        std::uint32_t* texture_free = nullptr;
        BufferSlot* buffers = nullptr;
        std::uint32_t* buffer_free = nullptr;
        PipelineSlot* pipelines = nullptr;
        std::uint32_t* pipeline_free = nullptr;

        if (!alloc_table(desc.texture_capacity, &textures, &texture_free) ||
            !alloc_table(desc.buffer_capacity, &buffers, &buffer_free) ||
            !alloc_table(desc.pipeline_capacity, &pipelines, &pipeline_free))
        {
            std::free(textures);
            std::free(texture_free);
            std::free(buffers);
            std::free(buffer_free);
            std::free(pipelines);
            std::free(pipeline_free);
            return rf::core::EStatus::OutOfMemory;
        }

        rf::core::FrameRingDesc ring_desc{};
        ring_desc.frames_in_flight = desc.frames_in_flight;
        ring_desc.instance_capacity = desc.instance_capacity;
        const rf::core::EStatus ring_status = ring_.init(ring_desc);

        if (ring_status != rf::core::EStatus::Ok)
        {
            std::free(textures);
            std::free(texture_free);
            std::free(buffers);
            std::free(buffer_free);
            std::free(pipelines);
            std::free(pipeline_free);
            return ring_status;
        }

        textures_ = textures;
        texture_free_ = texture_free;
        texture_capacity_ = desc.texture_capacity;
        texture_next_ = 0;
        texture_free_count_ = 0;
        buffers_ = buffers;
        buffer_free_ = buffer_free;
        buffer_capacity_ = desc.buffer_capacity;
        buffer_next_ = 0;
        buffer_free_count_ = 0;
        pipelines_ = pipelines;
        pipeline_free_ = pipeline_free;
        pipeline_capacity_ = desc.pipeline_capacity;
        pipeline_next_ = 0;
        pipeline_free_count_ = 0;
        inited_ = true;
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::begin_frame(std::uint64_t epoch)
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        std::uint32_t slot_index = 0;
        const rf::core::EStatus selected = ring_.select(epoch, slot_index);
        (void)slot_index;

        if (selected != rf::core::EStatus::Ok)
        {
            return selected;
        }

        if (epoch_is_open(epoch) || (have_begun_ && epoch == latest_begun_))
        {
            return rf::core::EStatus::Ok;
        }

        if (open_count_ >= k_max_open_epochs)
        {
            return rf::core::EStatus::BackendFailure;
        }

        open_epochs_[open_count_] = epoch;
        ++open_count_;
        latest_begun_ = epoch;
        have_begun_ = true;
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::end_frame(std::uint64_t epoch)
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        const rf::core::EStatus completed = ring_.complete_fence(epoch);

        if (completed != rf::core::EStatus::Ok)
        {
            return completed;
        }

        forget_epoch(epoch);

        if (!retire_resolved())
        {
            return rf::core::EStatus::BackendFailure;
        }

        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::create_texture(const rf::core::TextureDesc& desc,
                                               rf::core::TextureHandle& out)
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (desc.width == 0 || desc.height == 0)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        rf::gl::GLenum internal = 0;

        if (!texture_internal(desc.format, internal))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (table_full(texture_capacity_, texture_next_, texture_free_count_))
        {
            return rf::core::EStatus::OutOfCapacity;
        }

        if (!texture_procs())
        {
            return rf::core::EStatus::BackendFailure;
        }

        take_errors();
        rf::gl::GLint max_size = 0;
        rf::gl::glGetIntegerv(k_max_texture_size, &max_size);

        if (take_errors() || max_size <= 0)
        {
            return rf::core::EStatus::BackendFailure;
        }

        if (desc.width > static_cast<std::uint32_t>(max_size) ||
            desc.height > static_cast<std::uint32_t>(max_size))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        rf::gl::GLuint name = 0;
        rf::gl::glGenTextures(1, &name);

        if (name == 0 || take_errors())
        {
            if (name != 0)
            {
                rf::gl::glDeleteTextures(1, &name);
            }

            take_errors();
            return rf::core::EStatus::BackendFailure;
        }

        {
            TextureBind binding;
            (void)binding;
            rf::gl::glBindTexture(k_texture_2d, name);
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_min_filter,
                                    static_cast<rf::gl::GLint>(k_nearest));
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_mag_filter,
                                    static_cast<rf::gl::GLint>(k_nearest));
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_wrap_s,
                                    static_cast<rf::gl::GLint>(k_clamp_to_edge));
            rf::gl::glTexParameteri(k_texture_2d,
                                    k_texture_wrap_t,
                                    static_cast<rf::gl::GLint>(k_clamp_to_edge));
            rf::gl::glTexImage2D(k_texture_2d,
                                 0,
                                 static_cast<rf::gl::GLint>(internal),
                                 static_cast<rf::gl::GLsizei>(desc.width),
                                 static_cast<rf::gl::GLsizei>(desc.height),
                                 0,
                                 k_rgba,
                                 k_unsigned_byte,
                                 nullptr);
        }

        if (take_errors())
        {
            rf::gl::glDeleteTextures(1, &name);
            take_errors();
            return rf::core::EStatus::BackendFailure;
        }

        std::uint32_t index = 0;
        const rf::core::EStatus taken =
            take_index(texture_capacity_, texture_next_, texture_free_, texture_free_count_, index);

        if (taken != rf::core::EStatus::Ok)
        {
            rf::gl::glDeleteTextures(1, &name);
            take_errors();
            return taken;
        }

        textures_[index].name = name;
        textures_[index].width = desc.width;
        textures_[index].height = desc.height;
        textures_[index].format = static_cast<std::uint8_t>(desc.format);
        textures_[index].live = 1;
        out = rf::core::TextureHandle{index, textures_[index].generation};
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::destroy_texture(rf::core::TextureHandle handle)
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!texture_live(handle))
        {
            return rf::core::EStatus::StaleHandle;
        }

        const std::uint32_t name = textures_[handle.index].name;
        const rf::core::EStatus retired =
            retire_gpu(k_kind_texture, handle.index, handle.generation, name);

        if (retired != rf::core::EStatus::Ok)
        {
            return retired;
        }

        release_texture(handle.index);
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::upload_texture(rf::core::TextureHandle handle,
                                               const rf::core::TextureUpload& upload)
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!texture_live(handle))
        {
            return rf::core::EStatus::StaleHandle;
        }

        if (upload.pixels == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        const TextureSlot& slot = textures_[handle.index];

        if (upload.width != slot.width || upload.height != slot.height)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (upload.width > (std::numeric_limits<std::uint32_t>::max() / 4))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        const std::uint32_t tight = upload.width * 4;

        if (upload.stride_bytes < tight || (upload.stride_bytes % 4) != 0)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (upload.height != 0 &&
            upload.stride_bytes > (std::numeric_limits<std::uint32_t>::max() / upload.height))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        const std::uint32_t row_pixels = upload.stride_bytes / 4;

        if (row_pixels > static_cast<std::uint32_t>(std::numeric_limits<rf::gl::GLint>::max()))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!upload_procs())
        {
            return rf::core::EStatus::BackendFailure;
        }

        take_errors();

        {
            PixelStore store;
            TextureBind binding;
            (void)store;
            (void)binding;
            rf::gl::glPixelStorei(k_unpack_alignment, 1);
            rf::gl::glPixelStorei(k_unpack_row_length, static_cast<rf::gl::GLint>(row_pixels));
            rf::gl::glBindTexture(k_texture_2d, slot.name);
            rf::gl::glTexSubImage2D(k_texture_2d,
                                    0,
                                    0,
                                    0,
                                    static_cast<rf::gl::GLsizei>(upload.width),
                                    static_cast<rf::gl::GLsizei>(upload.height),
                                    k_rgba,
                                    k_unsigned_byte,
                                    upload.pixels);
        }

        if (take_errors())
        {
            return rf::core::EStatus::BackendFailure;
        }

        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::create_buffer(const rf::core::BufferDesc& desc,
                                              rf::core::BufferHandle& out)
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (desc.size_bytes == 0)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        rf::gl::GLenum target = 0;
        rf::gl::GLenum binding = 0;

        if (!buffer_target(desc.use, target, binding))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (table_full(buffer_capacity_, buffer_next_, buffer_free_count_))
        {
            return rf::core::EStatus::OutOfCapacity;
        }

        if (!buffer_procs())
        {
            return rf::core::EStatus::BackendFailure;
        }

        take_errors();
        rf::gl::GLuint name = 0;
        rf::gl::glGenBuffers(1, &name);

        if (name == 0 || take_errors())
        {
            if (name != 0)
            {
                rf::gl::glDeleteBuffers(1, &name);
            }

            take_errors();
            return rf::core::EStatus::BackendFailure;
        }

        {
            BufferBind bound(target, binding);
            (void)bound;
            rf::gl::glBindBuffer(target, name);
            rf::gl::glBufferData(target,
                                 static_cast<rf::gl::GLsizeiptr>(desc.size_bytes),
                                 nullptr,
                                 k_dynamic_draw);
        }

        if (take_errors())
        {
            rf::gl::glDeleteBuffers(1, &name);
            take_errors();
            return rf::core::EStatus::BackendFailure;
        }

        std::uint32_t index = 0;
        const rf::core::EStatus taken =
            take_index(buffer_capacity_, buffer_next_, buffer_free_, buffer_free_count_, index);

        if (taken != rf::core::EStatus::Ok)
        {
            rf::gl::glDeleteBuffers(1, &name);
            take_errors();
            return taken;
        }

        buffers_[index].name = name;
        buffers_[index].size_bytes = desc.size_bytes;
        buffers_[index].use = static_cast<std::uint8_t>(desc.use);
        buffers_[index].live = 1;
        out = rf::core::BufferHandle{index, buffers_[index].generation};
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::destroy_buffer(rf::core::BufferHandle handle)
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!buffer_live(handle))
        {
            return rf::core::EStatus::StaleHandle;
        }

        const std::uint32_t name = buffers_[handle.index].name;
        const rf::core::EStatus retired =
            retire_gpu(k_kind_buffer, handle.index, handle.generation, name);

        if (retired != rf::core::EStatus::Ok)
        {
            return retired;
        }

        release_buffer(handle.index);
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::write_buffer(rf::core::BufferHandle handle,
                                             std::uint32_t offset,
                                             const void* data,
                                             std::uint32_t size)
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!buffer_live(handle))
        {
            return rf::core::EStatus::StaleHandle;
        }

        const BufferSlot& slot = buffers_[handle.index];

        if (offset > slot.size_bytes || size > (slot.size_bytes - offset))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (size > 0 && data == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (size == 0)
        {
            return rf::core::EStatus::Ok;
        }

        if (!buffer_procs())
        {
            return rf::core::EStatus::BackendFailure;
        }

        rf::gl::GLenum target = 0;
        rf::gl::GLenum binding = 0;

        if (!buffer_target(static_cast<rf::core::EBufferUse>(slot.use), target, binding))
        {
            return rf::core::EStatus::BackendFailure;
        }

        take_errors();

        {
            BufferBind bound(target, binding);
            (void)bound;
            rf::gl::glBindBuffer(target, slot.name);
            rf::gl::glBufferSubData(target,
                                    static_cast<rf::gl::GLintptr>(offset),
                                    static_cast<rf::gl::GLsizeiptr>(size),
                                    data);
        }

        if (take_errors())
        {
            return rf::core::EStatus::BackendFailure;
        }

        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::create_pipeline(const rf::core::PipelineDesc& desc,
                                                rf::core::PipelineHandle& out)
    {
        return create_pipeline(desc, k_builtin_vertex, k_builtin_fragment, out);
    }

    rf::core::EStatus GlDevice::create_pipeline(const rf::core::PipelineDesc& desc,
                                                const char* vertex_source,
                                                const char* fragment_source,
                                                rf::core::PipelineHandle& out)
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!named_blend(desc.blend))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (vertex_source == nullptr || fragment_source == nullptr)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (table_full(pipeline_capacity_, pipeline_next_, pipeline_free_count_))
        {
            return rf::core::EStatus::OutOfCapacity;
        }

        if (!pipeline_procs())
        {
            return rf::core::EStatus::BackendFailure;
        }

        take_errors();
        rf::gl::GLuint program = 0;
        const rf::core::EStatus linked = link_program(vertex_source, fragment_source, program);

        if (linked != rf::core::EStatus::Ok)
        {
            return linked;
        }

        std::uint32_t index = 0;
        const rf::core::EStatus taken = take_index(pipeline_capacity_,
                                                   pipeline_next_,
                                                   pipeline_free_,
                                                   pipeline_free_count_,
                                                   index);

        if (taken != rf::core::EStatus::Ok)
        {
            rf::gl::glDeleteProgram(program);
            take_errors();
            return taken;
        }

        pipelines_[index].name = program;
        pipelines_[index].blend = static_cast<std::uint8_t>(desc.blend);
        pipelines_[index].live = 1;
        out = rf::core::PipelineHandle{index, pipelines_[index].generation};
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::destroy_pipeline(rf::core::PipelineHandle handle)
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!pipeline_live(handle))
        {
            return rf::core::EStatus::StaleHandle;
        }

        const std::uint32_t name = pipelines_[handle.index].name;
        const rf::core::EStatus retired =
            retire_gpu(k_kind_pipeline, handle.index, handle.generation, name);

        if (retired != rf::core::EStatus::Ok)
        {
            return retired;
        }

        release_pipeline(handle.index);
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::submit(const rf::core::CommandStream& stream)
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!finite_channel(stream.clear_r))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!finite_channel(stream.clear_g))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!finite_channel(stream.clear_b))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!finite_channel(stream.clear_a))
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (stream.draw_count > 0)
        {
            return rf::core::EStatus::Unsupported;
        }

        if (!clear_procs())
        {
            return rf::core::EStatus::BackendFailure;
        }

        take_errors();
        ClearMask saved{};

        if (!begin_clear(saved))
        {
            end_clear(saved);
            take_errors();
            return rf::core::EStatus::BackendFailure;
        }

        if (!aim_clear_buffer())
        {
            end_clear(saved);
            take_errors();
            return rf::core::EStatus::BackendFailure;
        }

        rf::gl::glClearColor(stream.clear_r, stream.clear_g, stream.clear_b, stream.clear_a);
        rf::gl::glClear(k_color_buffer_bit);
        const bool failed = take_errors();
        end_clear(saved);
        const bool restore_failed = take_errors();

        if (failed || restore_failed)
        {
            return rf::core::EStatus::BackendFailure;
        }

        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::texture_name(rf::core::TextureHandle handle,
                                             std::uint32_t& out) const
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!texture_live(handle))
        {
            return rf::core::EStatus::StaleHandle;
        }

        out = textures_[handle.index].name;
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::buffer_name(rf::core::BufferHandle handle, std::uint32_t& out) const
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!buffer_live(handle))
        {
            return rf::core::EStatus::StaleHandle;
        }

        out = buffers_[handle.index].name;
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::pipeline_name(rf::core::PipelineHandle handle,
                                              std::uint32_t& out) const
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!pipeline_live(handle))
        {
            return rf::core::EStatus::StaleHandle;
        }

        out = pipelines_[handle.index].name;
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::pipeline_blend(rf::core::PipelineHandle handle,
                                               rf::core::EBlendMode& out) const
    {
        if (!inited_)
        {
            return rf::core::EStatus::InvalidArgument;
        }

        if (!pipeline_live(handle))
        {
            return rf::core::EStatus::StaleHandle;
        }

        out = static_cast<rf::core::EBlendMode>(pipelines_[handle.index].blend);
        return rf::core::EStatus::Ok;
    }

    const rf::core::FrameRing& GlDevice::frame_ring() const
    {
        return ring_;
    }

    bool GlDevice::texture_live(rf::core::TextureHandle handle) const
    {
        if (handle.generation == 0 || handle.index >= texture_capacity_)
        {
            return false;
        }

        const TextureSlot& slot = textures_[handle.index];
        return slot.live != 0 && slot.generation == handle.generation;
    }

    bool GlDevice::buffer_live(rf::core::BufferHandle handle) const
    {
        if (handle.generation == 0 || handle.index >= buffer_capacity_)
        {
            return false;
        }

        const BufferSlot& slot = buffers_[handle.index];
        return slot.live != 0 && slot.generation == handle.generation;
    }

    bool GlDevice::pipeline_live(rf::core::PipelineHandle handle) const
    {
        if (handle.generation == 0 || handle.index >= pipeline_capacity_)
        {
            return false;
        }

        const PipelineSlot& slot = pipelines_[handle.index];
        return slot.live != 0 && slot.generation == handle.generation;
    }

    bool GlDevice::epoch_is_open(std::uint64_t epoch) const
    {
        for (std::uint32_t i = 0; i < open_count_; ++i)
        {
            if (open_epochs_[i] == epoch)
            {
                return true;
            }
        }

        return false;
    }

    void GlDevice::forget_epoch(std::uint64_t epoch)
    {
        std::uint32_t write = 0;

        for (std::uint32_t read = 0; read < open_count_; ++read)
        {
            if (open_epochs_[read] != epoch)
            {
                open_epochs_[write] = open_epochs_[read];
                ++write;
            }
        }

        open_count_ = write;
    }

    bool GlDevice::table_full(std::uint32_t capacity,
                              std::uint32_t next,
                              std::uint32_t free_count) const
    {
        return free_count == 0 && next >= capacity;
    }

    rf::core::EStatus GlDevice::take_index(std::uint32_t capacity,
                                           std::uint32_t& next,
                                           std::uint32_t* free_indices,
                                           std::uint32_t& free_count,
                                           std::uint32_t& index)
    {
        if (free_count > 0)
        {
            --free_count;
            index = free_indices[free_count];
            return rf::core::EStatus::Ok;
        }

        if (next >= capacity)
        {
            return rf::core::EStatus::OutOfCapacity;
        }

        index = next;
        ++next;
        return rf::core::EStatus::Ok;
    }

    rf::core::EStatus GlDevice::reserve_pending()
    {
        if (pending_count_ < pending_capacity_)
        {
            return rf::core::EStatus::Ok;
        }

        if (pending_capacity_ > (std::numeric_limits<std::uint32_t>::max() / 2))
        {
            return rf::core::EStatus::OutOfMemory;
        }

        const std::uint32_t grown = pending_capacity_ == 0 ? 4u : pending_capacity_ * 2;
        const std::size_t bytes = sizeof(PendingGpu) * static_cast<std::size_t>(grown);

        if (sizeof(PendingGpu) > (SIZE_MAX / static_cast<std::size_t>(grown)))
        {
            return rf::core::EStatus::OutOfMemory;
        }

        void* memory = std::realloc(pending_, bytes);

        if (memory == nullptr)
        {
            return rf::core::EStatus::OutOfMemory;
        }

        pending_ = static_cast<PendingGpu*>(memory);
        pending_capacity_ = grown;
        return rf::core::EStatus::Ok;
    }

    bool GlDevice::gpu_queued(const PendingGpu& entry) const
    {
        if (entry.kind == k_kind_texture)
        {
            return ring_.resolve(rf::core::TextureHandle{entry.index, entry.generation}) ==
                   rf::core::EStatus::Ok;
        }

        if (entry.kind == k_kind_buffer)
        {
            return ring_.resolve(rf::core::BufferHandle{entry.index, entry.generation}) ==
                   rf::core::EStatus::Ok;
        }

        return ring_.resolve(rf::core::PipelineHandle{entry.index, entry.generation}) ==
               rf::core::EStatus::Ok;
    }

    bool GlDevice::delete_gpu(std::uint8_t kind, std::uint32_t name)
    {
        if (name == 0)
        {
            return false;
        }

        if (kind == k_kind_texture && rf::gl::glDeleteTextures != nullptr)
        {
            rf::gl::glDeleteTextures(1, &name);
            return true;
        }

        if (kind == k_kind_buffer && rf::gl::glDeleteBuffers != nullptr)
        {
            rf::gl::glDeleteBuffers(1, &name);
            return true;
        }

        if (kind == k_kind_pipeline && rf::gl::glDeleteProgram != nullptr)
        {
            rf::gl::glDeleteProgram(name);
            return true;
        }

        return false;
    }

    bool GlDevice::retire_resolved()
    {
        bool ok = true;
        std::uint32_t write = 0;

        for (std::uint32_t read = 0; read < pending_count_; ++read)
        {
            if (gpu_queued(pending_[read]))
            {
                pending_[write] = pending_[read];
                ++write;
                continue;
            }

            if (!delete_gpu(pending_[read].kind, pending_[read].name) || take_errors())
            {
                pending_[write] = pending_[read];
                ++write;
                ok = false;
                continue;
            }
        }

        pending_count_ = write;
        return ok;
    }

    rf::core::EStatus GlDevice::retire_gpu(std::uint8_t kind,
                                           std::uint32_t index,
                                           std::uint32_t generation,
                                           std::uint32_t name)
    {
        if (open_count_ > 0)
        {
            const rf::core::EStatus reserved = reserve_pending();

            if (reserved != rf::core::EStatus::Ok)
            {
                return reserved;
            }

            const std::uint64_t epoch = open_epochs_[open_count_ - 1];
            rf::core::EStatus queued = rf::core::EStatus::InvalidArgument;

            if (kind == k_kind_texture)
            {
                queued = ring_.destroy(epoch, rf::core::TextureHandle{index, generation});
            }
            else if (kind == k_kind_buffer)
            {
                queued = ring_.destroy(epoch, rf::core::BufferHandle{index, generation});
            }
            else
            {
                queued = ring_.destroy(epoch, rf::core::PipelineHandle{index, generation});
            }

            if (queued != rf::core::EStatus::Ok)
            {
                return queued;
            }

            pending_[pending_count_].index = index;
            pending_[pending_count_].generation = generation;
            pending_[pending_count_].name = name;
            pending_[pending_count_].kind = kind;
            ++pending_count_;
            return rf::core::EStatus::Ok;
        }

        if (!delete_gpu(kind, name) || take_errors())
        {
            return rf::core::EStatus::BackendFailure;
        }

        return rf::core::EStatus::Ok;
    }

    void GlDevice::release_texture(std::uint32_t index)
    {
        textures_[index].live = 0;
        textures_[index].name = 0;
        bump_generation(textures_[index].generation);
        texture_free_[texture_free_count_] = index;
        ++texture_free_count_;
    }

    void GlDevice::release_buffer(std::uint32_t index)
    {
        buffers_[index].live = 0;
        buffers_[index].name = 0;
        bump_generation(buffers_[index].generation);
        buffer_free_[buffer_free_count_] = index;
        ++buffer_free_count_;
    }

    void GlDevice::release_pipeline(std::uint32_t index)
    {
        pipelines_[index].live = 0;
        pipelines_[index].name = 0;
        bump_generation(pipelines_[index].generation);
        pipeline_free_[pipeline_free_count_] = index;
        ++pipeline_free_count_;
    }
} // namespace rf::gl
