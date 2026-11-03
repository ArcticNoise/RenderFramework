#include <gtest/gtest.h>

#include <rf/rf.hpp>

TEST(ModuleInfo, name_is_rendering_core)
{
    EXPECT_STREQ(rf::core::ModuleInfo::name(), "Rendering.Core");
}

TEST(Version, current_is_0_1_0)
{
    constexpr rf::Version version = rf::Version::current();

    EXPECT_EQ(version.major, RF_VERSION_MAJOR);
    EXPECT_EQ(version.minor, RF_VERSION_MINOR);
    EXPECT_EQ(version.patch, RF_VERSION_PATCH);
    EXPECT_TRUE(version == rf::Version::current());
}
