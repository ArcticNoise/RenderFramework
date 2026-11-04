#pragma once

#include <cstdint>
#include <rf/core/EStatus.hpp>
#include <rf/core/buffer_handle.hpp>
#include <rf/core/pipeline_handle.hpp>
#include <rf/core/texture_handle.hpp>

namespace rf::core
{
    struct BufferDesc;
    struct CommandStream;
    struct PipelineDesc;
    struct TextureDesc;
    struct TextureUpload;

    class Device
    {
    public:
        virtual ~Device();

        Device(const Device&) = delete;
        Device& operator=(const Device&) = delete;

        virtual EStatus create_texture(const TextureDesc& desc, TextureHandle& out) = 0;
        virtual EStatus destroy_texture(TextureHandle handle) = 0;
        virtual EStatus upload_texture(TextureHandle handle, const TextureUpload& upload) = 0;

        virtual EStatus create_buffer(const BufferDesc& desc, BufferHandle& out) = 0;
        virtual EStatus destroy_buffer(BufferHandle handle) = 0;
        virtual EStatus write_buffer(BufferHandle handle,
                                     std::uint32_t offset,
                                     const void* data,
                                     std::uint32_t size) = 0;

        virtual EStatus create_pipeline(const PipelineDesc& desc, PipelineHandle& out) = 0;
        virtual EStatus destroy_pipeline(PipelineHandle handle) = 0;

        virtual EStatus submit(const CommandStream& stream) = 0;

    protected:
        Device() = default;
    };
} // namespace rf::core
