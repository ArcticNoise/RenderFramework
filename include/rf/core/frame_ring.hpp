#pragma once

#include <cstdint>
#include <rf/core/EStatus.hpp>
#include <rf/core/frame_slot.hpp>

namespace rf::core
{
    struct BufferHandle;
    struct FrameRingDesc;
    struct PipelineHandle;
    struct TextureHandle;

    class FrameRing
    {
    public:
        FrameRing();
        ~FrameRing();

        FrameRing(const FrameRing&) = delete;
        FrameRing& operator=(const FrameRing&) = delete;

        EStatus init(const FrameRingDesc& desc);
        EStatus select(std::uint64_t epoch, std::uint32_t& slot_index);
        EStatus slot(std::uint32_t index, FrameSlot& out) const;
        EStatus complete_fence(std::uint64_t epoch);
        EStatus destroy(std::uint64_t epoch, const BufferHandle& handle);
        EStatus destroy(std::uint64_t epoch, const TextureHandle& handle);
        EStatus destroy(std::uint64_t epoch, const PipelineHandle& handle);
        EStatus resolve(const BufferHandle& handle) const;
        EStatus resolve(const TextureHandle& handle) const;
        EStatus resolve(const PipelineHandle& handle) const;

    private:
        struct Pending;

        static constexpr std::uint8_t k_kind_texture = 1;
        static constexpr std::uint8_t k_kind_buffer = 2;
        static constexpr std::uint8_t k_kind_pipeline = 3;
        static constexpr std::uint32_t k_slot_capacity = 4;

        EStatus destroy_at(std::uint64_t epoch,
                           std::uint8_t kind,
                           std::uint32_t index,
                           std::uint32_t generation);
        EStatus resolve_at(std::uint8_t kind, std::uint32_t index, std::uint32_t generation) const;
        EStatus grow();
        void retire(std::uint64_t epoch);

        Pending* pending_ = nullptr;
        std::uint32_t pending_count_ = 0;
        std::uint32_t pending_capacity_ = 0;
        FrameSlot slots_[k_slot_capacity]{};
        std::uint8_t occupied_[k_slot_capacity]{};
        std::uint8_t fence_open_[k_slot_capacity]{};
        std::uint32_t frames_in_flight_ = 0;
        std::uint32_t instance_capacity_ = 0;
        std::uint64_t latest_epoch_ = 0;
        bool inited_ = false;
        bool started_ = false;
    };
} // namespace rf::core
