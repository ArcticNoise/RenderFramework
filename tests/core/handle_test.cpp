#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <rf/rf.hpp>
#include <type_traits>
#include <vector>

static_assert(!std::is_same_v<rf::core::TextureHandle, rf::core::BufferHandle>);
static_assert(!std::is_same_v<rf::core::TextureHandle, rf::core::MaterialHandle>);
static_assert(!std::is_same_v<rf::core::TextureHandle, rf::core::PipelineHandle>);
static_assert(!std::is_same_v<rf::core::BufferHandle, rf::core::MaterialHandle>);
static_assert(!std::is_same_v<rf::core::BufferHandle, rf::core::PipelineHandle>);
static_assert(!std::is_same_v<rf::core::MaterialHandle, rf::core::PipelineHandle>);

static_assert(std::is_trivially_copyable_v<rf::core::TextureHandle>);
static_assert(std::is_trivially_copyable_v<rf::core::BufferHandle>);
static_assert(std::is_trivially_copyable_v<rf::core::MaterialHandle>);
static_assert(std::is_trivially_copyable_v<rf::core::PipelineHandle>);

static_assert(std::is_same_v<std::underlying_type_t<rf::core::EStatus>, std::uint8_t>);

namespace
{
    // Generation 0 means empty and is never issued, so a wrapped counter skips it.
    void bump_generation(std::uint32_t& generation)
    {
        ++generation;

        if (generation == 0)
        {
            generation = 1;
        }
    }

    template <typename Handle>
    class HandleTable
    {
    public:
        explicit HandleTable(std::uint32_t capacity)
            : capacity_(capacity),
              generations_(capacity, 1),
              occupied_(capacity, 0)
        {
        }

        rf::core::EStatus create(Handle& out)
        {
            std::uint32_t index = 0;

            if (!free_.empty())
            {
                index = free_.back();
                free_.pop_back();
            }
            else if (next_ >= capacity_)
            {
                return rf::core::EStatus::OutOfCapacity;
            }
            else
            {
                index = next_;
                ++next_;
            }

            occupied_[index] = 1;
            ++live_;
            out = Handle{index, generations_[index]};
            return rf::core::EStatus::Ok;
        }

        rf::core::EStatus destroy(Handle handle)
        {
            if (resolve(handle) != rf::core::EStatus::Ok)
            {
                return rf::core::EStatus::StaleHandle;
            }

            occupied_[handle.index] = 0;
            bump_generation(generations_[handle.index]);
            free_.push_back(handle.index);
            --live_;
            return rf::core::EStatus::Ok;
        }

        rf::core::EStatus resolve(Handle handle) const
        {
            if (handle.generation == 0 || handle.index >= capacity_ ||
                occupied_[handle.index] == 0 || generations_[handle.index] != handle.generation)
            {
                return rf::core::EStatus::StaleHandle;
            }

            return rf::core::EStatus::Ok;
        }

        std::uint32_t live_count() const
        {
            return live_;
        }

    private:
        std::uint32_t capacity_ = 0;
        std::uint32_t next_ = 0;
        std::uint32_t live_ = 0;
        std::vector<std::uint32_t> generations_;
        std::vector<std::uint8_t> occupied_;
        std::vector<std::uint32_t> free_;
    };
} // namespace

template <typename Handle>
class HandleTypesTest : public testing::Test
{
};

using CoreHandles = testing::Types<rf::core::TextureHandle,
                                   rf::core::BufferHandle,
                                   rf::core::MaterialHandle,
                                   rf::core::PipelineHandle>;

TYPED_TEST_SUITE(HandleTypesTest, CoreHandles);

TEST(EStatus, enumerators_match_the_contract)
{
    EXPECT_EQ(static_cast<std::uint8_t>(rf::core::EStatus::Ok), 0);
    EXPECT_NE(rf::core::EStatus::InvalidArgument, rf::core::EStatus::Ok);
    EXPECT_NE(rf::core::EStatus::OutOfMemory, rf::core::EStatus::InvalidArgument);
    EXPECT_NE(rf::core::EStatus::OutOfCapacity, rf::core::EStatus::OutOfMemory);
    EXPECT_NE(rf::core::EStatus::StaleHandle, rf::core::EStatus::OutOfCapacity);
    EXPECT_NE(rf::core::EStatus::Unsupported, rf::core::EStatus::StaleHandle);
    EXPECT_NE(rf::core::EStatus::BackendFailure, rf::core::EStatus::Unsupported);
}

TEST(HandleTable, wrapped_generation_skips_zero)
{
    std::uint32_t generation = 0xffffffffu;
    bump_generation(generation);
    EXPECT_EQ(generation, 1u);

    generation = 1;
    bump_generation(generation);
    EXPECT_EQ(generation, 2u);
}

TYPED_TEST(HandleTypesTest, generation_zero_compares_unequal_to_issued)
{
    using Handle = TypeParam;

    static_assert(!(Handle{0, 1} == Handle{0, 0}));
    static_assert(!(Handle{4, 2} == Handle{}));

    HandleTable<Handle> one(1);
    Handle single{};

    ASSERT_EQ(one.create(single), rf::core::EStatus::Ok);
    EXPECT_EQ(single.index, 0u);
    EXPECT_NE(single.generation, 0u);
    EXPECT_FALSE((single == Handle{single.index, 0}));
    EXPECT_FALSE(single == Handle{});

    constexpr std::uint32_t count = 8;
    HandleTable<Handle> many(count);
    std::array<Handle, count> issued{};

    for (std::uint32_t i = 0; i < count; ++i)
    {
        ASSERT_EQ(many.create(issued[i]), rf::core::EStatus::Ok);
        EXPECT_EQ(issued[i].index, i);
        EXPECT_NE(issued[i].generation, 0u);
        EXPECT_FALSE((issued[i] == Handle{issued[i].index, 0}));
        EXPECT_FALSE(issued[i] == Handle{});
    }

    for (std::uint32_t i = 0; i < count; ++i)
    {
        for (std::uint32_t j = i + 1; j < count; ++j)
        {
            EXPECT_FALSE(issued[i] == issued[j]);
        }
    }
}

TYPED_TEST(HandleTypesTest, destroyed_handle_is_stale)
{
    using Handle = TypeParam;
    HandleTable<Handle> table(4);
    Handle first{};
    Handle second{};
    Handle third{};

    ASSERT_EQ(table.create(first), rf::core::EStatus::Ok);
    ASSERT_EQ(table.create(second), rf::core::EStatus::Ok);
    ASSERT_EQ(table.create(third), rf::core::EStatus::Ok);
    EXPECT_EQ(table.live_count(), 3u);
    EXPECT_EQ(table.resolve(first), rf::core::EStatus::Ok);

    ASSERT_EQ(table.destroy(first), rf::core::EStatus::Ok);
    EXPECT_EQ(table.live_count(), 2u);
    EXPECT_EQ(table.resolve(first), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(table.destroy(first), rf::core::EStatus::StaleHandle);
    EXPECT_FALSE((first == Handle{first.index, 0}));
    EXPECT_EQ(table.resolve(second), rf::core::EStatus::Ok);
    EXPECT_EQ(table.resolve(third), rf::core::EStatus::Ok);
    EXPECT_EQ(table.resolve(Handle{first.index, 99}), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(table.destroy(Handle{first.index, 99}), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(table.resolve(Handle{}), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(table.destroy(Handle{}), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(table.resolve(Handle{4, 1}), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(table.destroy(Handle{4, 1}), rf::core::EStatus::StaleHandle);

    ASSERT_EQ(table.destroy(second), rf::core::EStatus::Ok);

    Handle reused_second{};
    ASSERT_EQ(table.create(reused_second), rf::core::EStatus::Ok);
    EXPECT_EQ(reused_second.index, second.index);
    EXPECT_EQ(reused_second.generation, 2u);
    EXPECT_FALSE(reused_second == second);
    EXPECT_FALSE((reused_second == Handle{reused_second.index, 0}));
    EXPECT_EQ(table.resolve(second), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(table.resolve(reused_second), rf::core::EStatus::Ok);

    Handle reused_first{};
    ASSERT_EQ(table.create(reused_first), rf::core::EStatus::Ok);
    EXPECT_EQ(reused_first.index, first.index);
    EXPECT_EQ(reused_first.generation, 2u);
    EXPECT_EQ(table.resolve(first), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(table.resolve(third), rf::core::EStatus::Ok);
    EXPECT_EQ(table.live_count(), 3u);
}

TYPED_TEST(HandleTypesTest, order_is_index_then_generation)
{
    using Handle = TypeParam;
    constexpr Handle low{0, 1};
    constexpr Handle same_index_higher_generation{0, 2};
    constexpr Handle higher_index{1, 0};
    constexpr Handle higher_index_live{1, 1};

    static_assert(low < same_index_higher_generation);
    static_assert(same_index_higher_generation < higher_index);
    static_assert(low < higher_index_live);
    static_assert(!(higher_index < same_index_higher_generation));
    static_assert(!(low < low));
    static_assert(low == low);
    static_assert(!(low == same_index_higher_generation));
    static_assert(!(Handle{5, 1} == Handle{5, 0}));

    EXPECT_LT(low, same_index_higher_generation);
    EXPECT_LT(same_index_higher_generation, higher_index);
    EXPECT_LT(higher_index, higher_index_live);
    EXPECT_LT(low, higher_index_live);
    EXPECT_FALSE(low < low);
    EXPECT_FALSE(higher_index_live < low);
    EXPECT_TRUE(low == low);
    EXPECT_FALSE(low == same_index_higher_generation);
}

TYPED_TEST(HandleTypesTest, zero_one_and_many_live_handles)
{
    using Handle = TypeParam;

    HandleTable<Handle> none(0);
    Handle sentinel{4, 5};

    EXPECT_EQ(none.live_count(), 0u);
    EXPECT_EQ(none.create(sentinel), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(sentinel.index, 4u);
    EXPECT_EQ(sentinel.generation, 5u);
    EXPECT_EQ(none.resolve(Handle{0, 1}), rf::core::EStatus::StaleHandle);
    EXPECT_EQ(none.destroy(Handle{0, 0}), rf::core::EStatus::StaleHandle);

    HandleTable<Handle> one(1);
    Handle first{};

    ASSERT_EQ(one.create(first), rf::core::EStatus::Ok);
    EXPECT_EQ(one.live_count(), 1u);
    EXPECT_EQ(first.index, 0u);
    EXPECT_EQ(first.generation, 1u);
    EXPECT_EQ(one.resolve(first), rf::core::EStatus::Ok);

    Handle blocked{9, 9};

    EXPECT_EQ(one.create(blocked), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(blocked.index, 9u);
    EXPECT_EQ(blocked.generation, 9u);
    EXPECT_EQ(one.live_count(), 1u);

    ASSERT_EQ(one.destroy(first), rf::core::EStatus::Ok);
    EXPECT_EQ(one.live_count(), 0u);
    EXPECT_EQ(one.resolve(first), rf::core::EStatus::StaleHandle);

    ASSERT_EQ(one.create(first), rf::core::EStatus::Ok);
    EXPECT_EQ(first.index, 0u);
    EXPECT_EQ(first.generation, 2u);
    EXPECT_EQ(one.live_count(), 1u);
    EXPECT_FALSE((first == Handle{first.index, 0}));

    constexpr std::uint32_t count = 8;
    HandleTable<Handle> many(count);
    std::array<Handle, count> issued{};

    for (std::uint32_t i = 0; i < count; ++i)
    {
        ASSERT_EQ(many.create(issued[i]), rf::core::EStatus::Ok);
        EXPECT_EQ(issued[i].index, i);
        EXPECT_EQ(issued[i].generation, 1u);
    }

    EXPECT_EQ(many.live_count(), count);

    Handle overflow{3, 3};

    EXPECT_EQ(many.create(overflow), rf::core::EStatus::OutOfCapacity);
    EXPECT_EQ(overflow.index, 3u);
    EXPECT_EQ(overflow.generation, 3u);
    EXPECT_EQ(many.live_count(), count);

    for (std::uint32_t i = 0; i < count; ++i)
    {
        ASSERT_EQ(many.destroy(issued[i]), rf::core::EStatus::Ok);
        EXPECT_EQ(many.resolve(issued[i]), rf::core::EStatus::StaleHandle);
        EXPECT_FALSE((issued[i] == Handle{issued[i].index, 0}));
    }

    EXPECT_EQ(many.live_count(), 0u);

    for (std::uint32_t i = 0; i < count; ++i)
    {
        ASSERT_EQ(many.create(issued[i]), rf::core::EStatus::Ok);
        EXPECT_EQ(issued[i].generation, 2u);
        EXPECT_NE(issued[i].generation, 0u);
        EXPECT_FALSE((issued[i] == Handle{issued[i].index, 0}));
    }

    EXPECT_EQ(many.live_count(), count);

    std::array<std::uint32_t, count> indices{};

    for (std::uint32_t i = 0; i < count; ++i)
    {
        indices[i] = issued[i].index;
    }

    std::sort(indices.begin(), indices.end());

    for (std::uint32_t i = 0; i < count; ++i)
    {
        EXPECT_EQ(indices[i], i);
    }
}
