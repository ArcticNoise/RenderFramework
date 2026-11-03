#include <rf/ecs/module_info.hpp>

#include <gtest/gtest.h>

TEST(ModuleInfo, name_is_rendering_ecs)
{
    EXPECT_STREQ(rf::ecs::ModuleInfo::name(), "Rendering.ECS");
}
