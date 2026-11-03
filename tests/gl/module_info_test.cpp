#include <rf/gl/module_info.hpp>

#include <gtest/gtest.h>

TEST(ModuleInfo, name_is_rendering_backend_opengl)
{
    EXPECT_STREQ(rf::gl::ModuleInfo::name(), "Rendering.Backend.OpenGL");
}
