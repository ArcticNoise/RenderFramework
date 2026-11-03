#include <cstdint>
#include <cstdlib>
#include <limits>
#include <rf/core/buffer_handle.hpp>
#include <rf/core/frame_ring.hpp>
#include <rf/core/frame_ring_desc.hpp>
#include <rf/core/pipeline_handle.hpp>
#include <rf/core/texture_handle.hpp>

namespace rf::core
{
    struct FrameRing::Pending
    {
        std::uint64_t epoch;
        std::uint32_t index;
        std::uint32_t generation;
        std::uint8_t kind;
    };

    FrameRing::FrameRing() = default;

    FrameRing::~FrameRing()
    {
        std::free(pending_);
    }

    EStatus FrameRing::init(const FrameRingDesc& desc)
    {
        constexpr std::uint32_t k_frames_in_flight_max = 4;

        if (desc.frames_in_flight == 0 || desc.frames_in_flight > k_frames_in_flight_max)
        {
            return EStatus::InvalidArgument;
        }

        if (desc.frames_in_flight > 1 &&
            desc.instance_capacity >
                (std::numeric_limits<std::uint32_t>::max() / (desc.frames_in_flight - 1)))
        {
            return EStatus::InvalidArgument;
        }

        if (inited_)
        {
            return EStatus::InvalidArgument;
        }

        frames_in_flight_ = desc.frames_in_flight;
        instance_capacity_ = desc.instance_capacity;
        latest_epoch_ = 0;
        started_ = false;
        pending_count_ = 0;

        for (std::uint32_t i = 0; i < k_slot_capacity; ++i)
        {
            slots_[i] = FrameSlot{};
            occupied_[i] = 0;
            fence_open_[i] = 0;
        }

        for (std::uint32_t i = 0; i < frames_in_flight_; ++i)
        {
            slots_[i].instance_offset = i * instance_capacity_;
            slots_[i].instance_capacity = instance_capacity_;
        }

        inited_ = true;
        return EStatus::Ok;
    }

    EStatus FrameRing::select(std::uint64_t epoch, std::uint32_t& slot_index)
    {
        if (!inited_)
        {
            return EStatus::InvalidArgument;
        }

        if (!started_)
        {
            if (epoch != 0)
            {
                return EStatus::InvalidArgument;
            }
        }
        else if (epoch > latest_epoch_ + 1)
        {
            return EStatus::InvalidArgument;
        }
        else if (epoch < latest_epoch_)
        {
            return EStatus::InvalidArgument;
        }
        else if (epoch == latest_epoch_)
        {
            slot_index = static_cast<std::uint32_t>(epoch % frames_in_flight_);
            return EStatus::Ok;
        }

        const std::uint32_t index = static_cast<std::uint32_t>(epoch % frames_in_flight_);

        if (occupied_[index] != 0 && fence_open_[index] != 0)
        {
            return EStatus::OutOfCapacity;
        }

        slots_[index].epoch = epoch;
        occupied_[index] = 1;
        fence_open_[index] = 1;
        latest_epoch_ = epoch;
        started_ = true;
        slot_index = index;
        return EStatus::Ok;
    }

    EStatus FrameRing::slot(std::uint32_t index, FrameSlot& out) const
    {
        if (!inited_)
        {
            return EStatus::InvalidArgument;
        }

        if (index >= frames_in_flight_)
        {
            return EStatus::InvalidArgument;
        }

        out = slots_[index];
        return EStatus::Ok;
    }

    EStatus FrameRing::complete_fence(std::uint64_t epoch)
    {
        if (!inited_)
        {
            return EStatus::InvalidArgument;
        }

        if (!started_ || epoch > latest_epoch_)
        {
            return EStatus::InvalidArgument;
        }

        const std::uint32_t index = static_cast<std::uint32_t>(epoch % frames_in_flight_);

        if (occupied_[index] == 0)
        {
            return EStatus::InvalidArgument;
        }

        if (slots_[index].epoch == epoch)
        {
            if (fence_open_[index] != 0)
            {
                fence_open_[index] = 0;
                retire(epoch);
            }

            return EStatus::Ok;
        }

        if (slots_[index].epoch > epoch)
        {
            return EStatus::Ok;
        }

        return EStatus::InvalidArgument;
    }

    EStatus FrameRing::destroy(std::uint64_t epoch, const BufferHandle& handle)
    {
        return destroy_at(epoch, k_kind_buffer, handle.index, handle.generation);
    }

    EStatus FrameRing::destroy(std::uint64_t epoch, const TextureHandle& handle)
    {
        return destroy_at(epoch, k_kind_texture, handle.index, handle.generation);
    }

    EStatus FrameRing::destroy(std::uint64_t epoch, const PipelineHandle& handle)
    {
        return destroy_at(epoch, k_kind_pipeline, handle.index, handle.generation);
    }

    EStatus FrameRing::resolve(const BufferHandle& handle) const
    {
        return resolve_at(k_kind_buffer, handle.index, handle.generation);
    }

    EStatus FrameRing::resolve(const TextureHandle& handle) const
    {
        return resolve_at(k_kind_texture, handle.index, handle.generation);
    }

    EStatus FrameRing::resolve(const PipelineHandle& handle) const
    {
        return resolve_at(k_kind_pipeline, handle.index, handle.generation);
    }

    EStatus FrameRing::destroy_at(std::uint64_t epoch,
                                  std::uint8_t kind,
                                  std::uint32_t index,
                                  std::uint32_t generation)
    {
        if (!inited_)
        {
            return EStatus::InvalidArgument;
        }

        if (generation == 0)
        {
            return EStatus::InvalidArgument;
        }

        if (!started_ || epoch > latest_epoch_)
        {
            return EStatus::InvalidArgument;
        }

        const std::uint32_t slot_index = static_cast<std::uint32_t>(epoch % frames_in_flight_);

        if (occupied_[slot_index] == 0 || slots_[slot_index].epoch != epoch ||
            fence_open_[slot_index] == 0)
        {
            return EStatus::InvalidArgument;
        }

        for (std::uint32_t i = 0; i < pending_count_; ++i)
        {
            if (pending_[i].kind == kind && pending_[i].index == index &&
                pending_[i].generation == generation && pending_[i].epoch == epoch)
            {
                return EStatus::Ok;
            }
        }

        if (pending_count_ == pending_capacity_)
        {
            const EStatus grown = grow();

            if (grown != EStatus::Ok)
            {
                return grown;
            }
        }

        std::uint32_t at = pending_count_;

        while (at > 0 && pending_[at - 1].epoch > epoch)
        {
            --at;
        }

        for (std::uint32_t i = pending_count_; i > at; --i)
        {
            pending_[i] = pending_[i - 1];
        }

        pending_[at].epoch = epoch;
        pending_[at].index = index;
        pending_[at].generation = generation;
        pending_[at].kind = kind;
        ++pending_count_;
        return EStatus::Ok;
    }

    EStatus FrameRing::resolve_at(std::uint8_t kind,
                                  std::uint32_t index,
                                  std::uint32_t generation) const
    {
        if (!inited_)
        {
            return EStatus::InvalidArgument;
        }

        if (generation == 0)
        {
            return EStatus::StaleHandle;
        }

        for (std::uint32_t i = 0; i < pending_count_; ++i)
        {
            if (pending_[i].kind == kind && pending_[i].index == index &&
                pending_[i].generation == generation)
            {
                return EStatus::Ok;
            }
        }

        return EStatus::StaleHandle;
    }

    EStatus FrameRing::grow()
    {
        if (pending_capacity_ > (std::numeric_limits<std::uint32_t>::max() / 2))
        {
            return EStatus::OutOfMemory;
        }

        const std::uint32_t grown = pending_capacity_ == 0 ? 1u : pending_capacity_ * 2u;

        if (sizeof(Pending) > (SIZE_MAX / static_cast<std::size_t>(grown)))
        {
            return EStatus::OutOfMemory;
        }

        void* memory = std::realloc(pending_, sizeof(Pending) * static_cast<std::size_t>(grown));

        if (memory == nullptr)
        {
            return EStatus::OutOfMemory;
        }

        pending_ = static_cast<Pending*>(memory);
        pending_capacity_ = grown;
        return EStatus::Ok;
    }

    void FrameRing::retire(std::uint64_t epoch)
    {
        std::uint32_t write = 0;

        for (std::uint32_t read = 0; read < pending_count_; ++read)
        {
            if (pending_[read].epoch != epoch)
            {
                if (write != read)
                {
                    pending_[write] = pending_[read];
                }

                ++write;
            }
        }

        pending_count_ = write;
    }
} // namespace rf::core
