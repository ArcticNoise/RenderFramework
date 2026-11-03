#include <gtest/gtest.h>

#include <rf/gl/module_info.hpp>

TEST(ModuleInfo, name_is_rendering_backend_opengl)
{
    EXPECT_STREQ(rf::gl::ModuleInfo::name(), "Rendering.Backend.OpenGL");
}
