#pragma once

#include <cstdint>
#include <rf/core/EBlendMode.hpp>
#include <rf/core/device.hpp>
#include <rf/core/frame_ring.hpp>

namespace rf::core
{
    struct GpuSpriteInstance;
}

namespace rf::gl
{
    struct GlDeviceDesc;

    class GlDevice : public rf::core::Device
    {
    public:
        GlDevice();
        ~GlDevice() override;

        GlDevice(const GlDevice&) = delete;
        GlDevice& operator=(const GlDevice&) = delete;

        rf::core::EStatus init(const GlDeviceDesc& desc);
        rf::core::EStatus begin_frame(std::uint64_t epoch);
        rf::core::EStatus end_frame(std::uint64_t epoch);

        rf::core::EStatus create_texture(const rf::core::TextureDesc& desc,
                                         rf::core::TextureHandle& out) override;
        rf::core::EStatus destroy_texture(rf::core::TextureHandle handle) override;
        rf::core::EStatus upload_texture(rf::core::TextureHandle handle,
                                         const rf::core::TextureUpload& upload) override;

        rf::core::EStatus create_buffer(const rf::core::BufferDesc& desc,
                                        rf::core::BufferHandle& out) override;
        rf::core::EStatus destroy_buffer(rf::core::BufferHandle handle) override;
        rf::core::EStatus write_buffer(rf::core::BufferHandle handle,
                                       std::uint32_t offset,
                                       const void* data,
                                       std::uint32_t size) override;

        rf::core::EStatus create_pipeline(const rf::core::PipelineDesc& desc,
                                          rf::core::PipelineHandle& out) override;
        rf::core::EStatus create_pipeline(const rf::core::PipelineDesc& desc,
                                          const char* vertex_source,
                                          const char* fragment_source,
                                          rf::core::PipelineHandle& out);
        rf::core::EStatus destroy_pipeline(rf::core::PipelineHandle handle) override;

        rf::core::EStatus submit(const rf::core::CommandStream& stream) override;

        rf::core::EStatus texture_name(rf::core::TextureHandle handle, std::uint32_t& out) const;
        rf::core::EStatus buffer_name(rf::core::BufferHandle handle, std::uint32_t& out) const;
        rf::core::EStatus pipeline_name(rf::core::PipelineHandle handle, std::uint32_t& out) const;
        rf::core::EStatus pipeline_blend(rf::core::PipelineHandle handle,
                                         rf::core::EBlendMode& out) const;

        const rf::core::FrameRing& frame_ring() const;

    private:
        struct TextureSlot;
        struct BufferSlot;
        struct PipelineSlot;
        struct PendingGpu;

        bool texture_live(rf::core::TextureHandle handle) const;
        bool buffer_live(rf::core::BufferHandle handle) const;
        bool pipeline_live(rf::core::PipelineHandle handle) const;
        bool epoch_is_open(std::uint64_t epoch) const;
        void forget_epoch(std::uint64_t epoch);
        bool table_full(std::uint32_t capacity, std::uint32_t next, std::uint32_t free_count) const;
        rf::core::EStatus take_index(std::uint32_t capacity,
                                     std::uint32_t& next,
                                     std::uint32_t* free_indices,
                                     std::uint32_t& free_count,
                                     std::uint32_t& index);
        rf::core::EStatus reserve_pending();
        bool gpu_queued(const PendingGpu& entry) const;
        bool delete_gpu(std::uint8_t kind, std::uint32_t name);
        bool retire_resolved();
        rf::core::EStatus retire_gpu(std::uint8_t kind,
                                     std::uint32_t index,
                                     std::uint32_t generation,
                                     std::uint32_t name);
        void release_texture(std::uint32_t index);
        void release_buffer(std::uint32_t index);
        void release_pipeline(std::uint32_t index);
        rf::core::EStatus validate_draws(const rf::core::CommandStream& stream) const;
        rf::core::EStatus prepare_tiles(const rf::core::CommandStream& stream);
        rf::core::EStatus ensure_draw_objects();
        rf::core::EStatus check_draw_programs(const rf::core::CommandStream& stream);
        rf::core::EStatus execute_draws(const rf::core::CommandStream& stream);
        rf::core::EStatus write_instance_segment(const rf::core::GpuSpriteInstance* instances,
                                                 std::uint32_t count,
                                                 std::uint32_t& segment);
        rf::core::EStatus fence_instance_segment(std::uint32_t segment);
        void release_draw_objects();
        bool draw_procs() const;
        static const char* sprite_vertex();
        static const char* sprite_fragment();

        static constexpr std::uint8_t k_kind_texture = 1;
        static constexpr std::uint8_t k_kind_buffer = 2;
        static constexpr std::uint8_t k_kind_pipeline = 3;
        static constexpr std::uint32_t k_max_open_epochs = 4;
        static constexpr std::uint32_t k_instance_ring = 3;

        rf::core::FrameRing ring_;
        TextureSlot* textures_ = nullptr;
        std::uint32_t* texture_free_ = nullptr;
        std::uint32_t texture_capacity_ = 0;
        std::uint32_t texture_next_ = 0;
        std::uint32_t texture_free_count_ = 0;
        BufferSlot* buffers_ = nullptr;
        std::uint32_t* buffer_free_ = nullptr;
        std::uint32_t buffer_capacity_ = 0;
        std::uint32_t buffer_next_ = 0;
        std::uint32_t buffer_free_count_ = 0;
        PipelineSlot* pipelines_ = nullptr;
        std::uint32_t* pipeline_free_ = nullptr;
        std::uint32_t pipeline_capacity_ = 0;
        std::uint32_t pipeline_next_ = 0;
        std::uint32_t pipeline_free_count_ = 0;
        PendingGpu* pending_ = nullptr;
        std::uint32_t pending_count_ = 0;
        std::uint32_t pending_capacity_ = 0;
        std::uint64_t open_epochs_[k_max_open_epochs]{};
        std::uint32_t open_count_ = 0;
        std::uint64_t latest_begun_ = 0;
        bool have_begun_ = false;
        bool inited_ = false;
        std::uint32_t frames_in_flight_ = 0;
        std::uint32_t instance_capacity_ = 0;
        std::uint32_t quad_array_ = 0;
        std::uint32_t instance_names_[k_instance_ring] = {};
        void* instance_fences_[k_instance_ring] = {};
        std::uint32_t instance_bytes_[k_instance_ring] = {};
        std::uint32_t instance_ring_ = 0;
        std::uint32_t white_name_ = 0;
        std::uint32_t tile_name_ = 0;
        std::uint32_t tile_width_ = 0;
        std::uint32_t tile_height_ = 0;
        std::int32_t max_texture_size_ = -1;
    };
} // namespace rf::gl
