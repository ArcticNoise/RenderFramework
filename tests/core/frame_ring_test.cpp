#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <rf/rf.hpp>
#include <type_traits>

namespace
{
    rf::core::FrameRingDesc desc_for(std::uint32_t frames_in_flight,
                                     std::uint32_t instance_capacity)
    {
        rf::core::FrameRingDesc desc{};
        desc.frames_in_flight = frames_in_flight;
        desc.instance_capacity = instance_capacity;
        return desc;
    }

    rf::core::BufferHandle buffer(std::uint32_t index, std::uint32_t generation)
    {
        return rf::core::BufferHandle{index, generation};
    }

    rf::core::TextureHandle texture(std::uint32_t index, std::uint32_t generation)
    {
        return rf::core::TextureHandle{index, generation};
    }

    rf::core::PipelineHandle pipeline(std::uint32_t index, std::uint32_t generation)
    {
        return rf::core::PipelineHandle{index, generation};
    }
} // namespace

TEST(FrameRing, records_match_the_contract)
{
    static_assert(std::is_trivially_copyable_v<rf::core::FrameRingDesc>);
    static_assert(std::is_trivially_destructible_v<rf::core::FrameRingDesc>);
    static_assert(std::is_trivially_copyable_v<rf::core::FrameSlot>);
    static_assert(std::is_trivially_destructible_v<rf::core::FrameSlot>);
    static_assert(!std::is_copy_constructible_v<rf::core::FrameRing>);
    static_assert(!std::is_copy_assignable_v<rf::core::FrameRing>);
    static_assert(!std::is_trivially_copyable_v<rf::core::FrameRing>);

    EXPECT_EQ(rf::core::k_frames_in_flight_default, 2u);

    const rf::core::FrameRingDesc zeroed{};
    EXPECT_EQ(zeroed.frames_in_flight, 0u);
    EXPECT_EQ(zeroed.instance_capacity, 0u);

    const rf::core::FrameSlot slot{};
    EXPECT_EQ(slot.epoch, 0u);
    EXPECT_EQ(slot.instance_buffer, rf::core::BufferHandle{});
    EXPECT_EQ(slot.instance_offset, 0u);
    EXPECT_EQ(slot.instance_capacity, 0u);
}

TEST(FrameRing, zero_and_five_frames_are_invalid_argument)
{
    rf::core::FrameRing ring;
    std::uint32_t slot_index = 9;

    EXPECT_EQ(ring.init(desc_for(0, 4)), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(ring.select(0, slot_index), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(slot_index, 9u);

    EXPECT_EQ(ring.init(desc_for(5, 4)), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(ring.select(0, slot_index), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(slot_index, 9u);

    EXPECT_EQ(ring.init(desc_for(2, 4)), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.init(desc_for(2, 4)), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(ring.select(0, slot_index), rf::core::EStatus::Ok);
    EXPECT_EQ(slot_index, 0u);
}

TEST(FrameRing, last_slot_offset_must_fit)
{
    rf::core::FrameRing ring;
    const std::uint32_t limit = std::numeric_limits<std::uint32_t>::max() / 3u;

    EXPECT_EQ(ring.init(desc_for(4, limit + 1u)), rf::core::EStatus::InvalidArgument);

    ASSERT_EQ(ring.init(desc_for(4, limit)), rf::core::EStatus::Ok);

    rf::core::FrameSlot slot{};
    slot.instance_offset = 1;
    ASSERT_EQ(ring.slot(3, slot), rf::core::EStatus::Ok);
    EXPECT_EQ(slot.instance_offset, limit * 3u);
    EXPECT_EQ(slot.instance_capacity, limit);
    EXPECT_EQ(slot.epoch, 0u);
}

TEST(FrameRing, epoch_zero_and_one_select_different_slots)
{
    rf::core::FrameRing ring;
    ASSERT_EQ(ring.init(desc_for(rf::core::k_frames_in_flight_default, 3)), rf::core::EStatus::Ok);

    rf::core::FrameSlot prepared{};
    prepared.epoch = 7;
    EXPECT_EQ(ring.slot(0, prepared), rf::core::EStatus::Ok);
    EXPECT_EQ(prepared.epoch, 0u);
    EXPECT_EQ(prepared.instance_buffer, rf::core::BufferHandle{});
    EXPECT_EQ(prepared.instance_offset, 0u);
    EXPECT_EQ(prepared.instance_capacity, 3u);

    prepared.epoch = 7;
    EXPECT_EQ(ring.slot(1, prepared), rf::core::EStatus::Ok);
    EXPECT_EQ(prepared.instance_offset, 3u);
    EXPECT_EQ(prepared.instance_capacity, 3u);

    std::uint32_t slot_index = 9;
    EXPECT_EQ(ring.select(0, slot_index), rf::core::EStatus::Ok);
    EXPECT_EQ(slot_index, 0u);
    EXPECT_EQ(ring.slot(0, prepared), rf::core::EStatus::Ok);
    EXPECT_EQ(prepared.epoch, 0u);

    slot_index = 9;
    EXPECT_EQ(ring.select(1, slot_index), rf::core::EStatus::Ok);
    EXPECT_EQ(slot_index, 1u);
    EXPECT_NE(slot_index, 0u);
    EXPECT_EQ(ring.slot(1, prepared), rf::core::EStatus::Ok);
    EXPECT_EQ(prepared.epoch, 1u);
    EXPECT_EQ(prepared.instance_offset, 3u);
    EXPECT_EQ(prepared.instance_buffer, rf::core::BufferHandle{});

    slot_index = 9;
    EXPECT_EQ(ring.select(1, slot_index), rf::core::EStatus::Ok);
    EXPECT_EQ(slot_index, 1u);
    EXPECT_EQ(ring.slot(1, prepared), rf::core::EStatus::Ok);
    EXPECT_EQ(prepared.epoch, 1u);
}

TEST(FrameRing, epoch_two_reuses_slot_zero_only_after_fence)
{
    rf::core::FrameRing ring;
    ASSERT_EQ(ring.init(desc_for(2, 1)), rf::core::EStatus::Ok);

    std::uint32_t slot_index = 4;
    ASSERT_EQ(ring.select(0, slot_index), rf::core::EStatus::Ok);
    ASSERT_EQ(ring.select(1, slot_index), rf::core::EStatus::Ok);

    slot_index = 4;
    EXPECT_EQ(ring.select(2, slot_index), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(slot_index, 4u);

    rf::core::FrameSlot slot{};
    slot.epoch = 9;
    ASSERT_EQ(ring.slot(0, slot), rf::core::EStatus::Ok);
    EXPECT_EQ(slot.epoch, 0u);

    EXPECT_EQ(ring.complete_fence(0), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.select(2, slot_index), rf::core::EStatus::Ok);
    EXPECT_EQ(slot_index, 0u);
    ASSERT_EQ(ring.slot(0, slot), rf::core::EStatus::Ok);
    EXPECT_EQ(slot.epoch, 2u);
    EXPECT_EQ(slot.instance_offset, 0u);
    EXPECT_EQ(slot.instance_capacity, 1u);

    EXPECT_EQ(ring.complete_fence(0), rf::core::EStatus::Ok);
}

TEST(FrameRing, destroy_during_epoch_zero_is_live_until_epoch_two)
{
    rf::core::FrameRing ring;
    ASSERT_EQ(ring.init(desc_for(2, 8)), rf::core::EStatus::Ok);

    std::uint32_t slot_index = 0;
    ASSERT_EQ(ring.select(0, slot_index), rf::core::EStatus::Ok);

    const rf::core::BufferHandle resource = buffer(5, 1);
    EXPECT_EQ(ring.destroy(0, resource), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(resource), rf::core::EStatus::Ok);

    ASSERT_EQ(ring.select(1, slot_index), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(resource), rf::core::EStatus::Ok);

    slot_index = 3;
    EXPECT_EQ(ring.select(2, slot_index), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(slot_index, 3u);
    EXPECT_EQ(ring.resolve(resource), rf::core::EStatus::Ok);

    EXPECT_EQ(ring.complete_fence(0), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(resource), rf::core::EStatus::StaleHandle);

    EXPECT_EQ(ring.select(2, slot_index), rf::core::EStatus::Ok);
    EXPECT_EQ(slot_index, 0u);
    EXPECT_EQ(ring.resolve(resource), rf::core::EStatus::StaleHandle);
}

TEST(FrameRing, one_frame_reuses_after_its_fence)
{
    rf::core::FrameRing ring;
    ASSERT_EQ(ring.init(desc_for(1, 0)), rf::core::EStatus::Ok);

    std::uint32_t slot_index = 2;
    EXPECT_EQ(ring.select(0, slot_index), rf::core::EStatus::Ok);
    EXPECT_EQ(slot_index, 0u);

    rf::core::FrameSlot slot{};
    ASSERT_EQ(ring.slot(0, slot), rf::core::EStatus::Ok);
    EXPECT_EQ(slot.instance_offset, 0u);
    EXPECT_EQ(slot.instance_capacity, 0u);

    slot_index = 2;
    EXPECT_EQ(ring.select(1, slot_index), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(slot_index, 2u);

    EXPECT_EQ(ring.destroy(0, texture(1, 1)), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(texture(1, 1)), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.complete_fence(0), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(texture(1, 1)), rf::core::EStatus::StaleHandle);

    EXPECT_EQ(ring.select(1, slot_index), rf::core::EStatus::Ok);
    EXPECT_EQ(slot_index, 0u);
    ASSERT_EQ(ring.slot(0, slot), rf::core::EStatus::Ok);
    EXPECT_EQ(slot.epoch, 1u);
}

TEST(FrameRing, max_frames_keep_epoch_zero_until_its_fence)
{
    rf::core::FrameRing ring;
    ASSERT_EQ(ring.init(desc_for(4, 2)), rf::core::EStatus::Ok);

    std::uint32_t slot_index = 0;

    for (std::uint32_t epoch = 0; epoch < 4; ++epoch)
    {
        EXPECT_EQ(ring.select(epoch, slot_index), rf::core::EStatus::Ok);
        EXPECT_EQ(slot_index, epoch);
    }

    const rf::core::PipelineHandle resource = pipeline(3, 2);
    EXPECT_EQ(ring.destroy(0, resource), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(resource), rf::core::EStatus::Ok);

    slot_index = 6;
    EXPECT_EQ(ring.select(4, slot_index), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(slot_index, 6u);
    EXPECT_EQ(ring.resolve(resource), rf::core::EStatus::Ok);

    EXPECT_EQ(ring.complete_fence(0), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(resource), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(ring.select(4, slot_index), rf::core::EStatus::Ok);
    EXPECT_EQ(slot_index, 0u);

    rf::core::FrameSlot slot{};
    ASSERT_EQ(ring.slot(3, slot), rf::core::EStatus::Ok);
    EXPECT_EQ(slot.epoch, 3u);
    EXPECT_EQ(slot.instance_offset, 6u);
    EXPECT_EQ(slot.instance_capacity, 2u);
}

TEST(FrameRing, many_destroys_retire_by_epoch_not_index)
{
    rf::core::FrameRing ring;
    ASSERT_EQ(ring.init(desc_for(2, 1)), rf::core::EStatus::Ok);

    std::uint32_t slot_index = 0;
    ASSERT_EQ(ring.select(0, slot_index), rf::core::EStatus::Ok);

    const rf::core::BufferHandle high = buffer(100, 1);
    const rf::core::BufferHandle low = buffer(1, 1);
    const rf::core::TextureHandle picture = texture(1, 4);
    const rf::core::PipelineHandle pipe = pipeline(1, 1);

    EXPECT_EQ(ring.destroy(0, high), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.destroy(0, low), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.destroy(0, high), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.destroy(0, picture), rf::core::EStatus::Ok);

    ASSERT_EQ(ring.select(1, slot_index), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.destroy(1, pipe), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.destroy(1, high), rf::core::EStatus::Ok);

    EXPECT_EQ(ring.resolve(high), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(low), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(picture), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(pipe), rf::core::EStatus::Ok);

    EXPECT_EQ(ring.complete_fence(0), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(low), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(ring.resolve(picture), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(ring.resolve(high), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(pipe), rf::core::EStatus::Ok);

    EXPECT_EQ(ring.complete_fence(1), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(high), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(ring.resolve(pipe), rf::core::EStatus::StaleHandle);
}

TEST(FrameRing, rejected_calls_leave_outputs_unchanged)
{
    rf::core::FrameRing ring;
    std::uint32_t slot_index = 5;
    rf::core::FrameSlot slot{};
    slot.epoch = 11;
    slot.instance_offset = 13;

    EXPECT_EQ(ring.select(0, slot_index), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(slot_index, 5u);
    EXPECT_EQ(ring.slot(0, slot), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(slot.epoch, 11u);
    EXPECT_EQ(slot.instance_offset, 13u);
    EXPECT_EQ(ring.complete_fence(0), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(ring.destroy(0, buffer(1, 1)), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(ring.resolve(buffer(1, 1)), rf::core::EStatus::InvalidArgument);

    ASSERT_EQ(ring.init(desc_for(2, 4)), rf::core::EStatus::Ok);

    EXPECT_EQ(ring.select(1, slot_index), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(slot_index, 5u);
    EXPECT_EQ(ring.destroy(0, buffer(1, 0)), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(ring.resolve(buffer(1, 0)), rf::core::EStatus::StaleHandle);

    ASSERT_EQ(ring.select(0, slot_index), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.select(2, slot_index), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(slot_index, 0u);

    EXPECT_EQ(ring.destroy(1, buffer(2, 1)), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(ring.resolve(buffer(2, 1)), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(ring.complete_fence(1), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(ring.slot(2, slot), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(slot.epoch, 11u);

    EXPECT_EQ(ring.destroy(0, buffer(2, 1)), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.complete_fence(0), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.destroy(0, buffer(2, 1)), rf::core::EStatus::InvalidArgument);
    EXPECT_EQ(ring.resolve(buffer(2, 1)), rf::core::EStatus::StaleHandle);
}

TEST(FrameRing, several_epochs_alternate_slots)
{
    rf::core::FrameRing ring;
    ASSERT_EQ(ring.init(desc_for(2, 5)), rf::core::EStatus::Ok);

    std::uint32_t slot_index = 0;

    for (std::uint64_t epoch = 0; epoch < 8; ++epoch)
    {
        if (epoch >= 2)
        {
            ASSERT_EQ(ring.complete_fence(epoch - 2), rf::core::EStatus::Ok);
        }

        EXPECT_EQ(ring.select(epoch, slot_index), rf::core::EStatus::Ok);
        EXPECT_EQ(slot_index, static_cast<std::uint32_t>(epoch % 2));

        const rf::core::BufferHandle resource = buffer(static_cast<std::uint32_t>(epoch), 1);
        EXPECT_EQ(ring.destroy(epoch, resource), rf::core::EStatus::Ok);
        EXPECT_EQ(ring.resolve(resource), rf::core::EStatus::Ok);
    }

    EXPECT_EQ(ring.resolve(buffer(6, 1)), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(buffer(7, 1)), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(buffer(5, 1)), rf::core::EStatus::StaleHandle);

    EXPECT_EQ(ring.complete_fence(6), rf::core::EStatus::Ok);
    EXPECT_EQ(ring.resolve(buffer(6, 1)), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(ring.resolve(buffer(7, 1)), rf::core::EStatus::Ok);
}
