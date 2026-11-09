add_executable(
    rf_core_tests
    core/module_info_test.cpp
    core/handle_test.cpp
    core/material_sprite_test.cpp
    core/camera_matrices_test.cpp
    core/command_build_test.cpp
    core/sprite_rotation_test.cpp
    core/light_tile_test.cpp
    core/frame_ring_test.cpp
    core/sort_key_test.cpp)
target_link_libraries(rf_core_tests PRIVATE Rendering.Core GTest::gtest_main rf_warnings)
rf_msvc_no_exceptions(rf_core_tests)

add_executable(
    rf_ecs_tests
    ecs/module_info_test.cpp
    ecs/late_system_test.cpp
    ecs/extract_test.cpp
    ecs/realistic_hash_test.cpp)
target_link_libraries(rf_ecs_tests PRIVATE Rendering.ECS GTest::gtest_main rf_warnings)
rf_msvc_no_exceptions(rf_ecs_tests)

add_executable(
    rf_gl_tests
    gl/module_info_test.cpp
    gl/window_test.cpp
    gl/gl_context_test.cpp
    gl/gl_loader_test.cpp
    gl/gl_device_test.cpp
    gl/clear_golden_test.cpp
    gl/sprite_golden_test.cpp
    gl/instanced_submit_test.cpp)
target_link_libraries(rf_gl_tests PRIVATE Rendering.Backend.OpenGL GTest::gtest_main rf_warnings)
rf_msvc_no_exceptions(rf_gl_tests)
target_include_directories(rf_gl_tests PRIVATE "${CMAKE_SOURCE_DIR}/src/gl")
target_compile_definitions(rf_gl_tests PRIVATE "RF_SOURCE_DIR=\"${CMAKE_SOURCE_DIR}\"")
if(WIN32)
    find_package(OpenGL REQUIRED)
    target_link_libraries(rf_gl_tests PRIVATE OpenGL::GL)
elseif(UNIX)
    find_package(OpenGL REQUIRED)
    target_link_libraries(rf_gl_tests PRIVATE OpenGL::GL)
endif()

add_test(NAME rf_core_tests COMMAND rf_core_tests)
add_test(NAME rf_ecs_tests COMMAND rf_ecs_tests)
add_test(NAME rf_gl_tests COMMAND rf_gl_tests)

add_custom_target(rf_tests DEPENDS rf_core_tests rf_ecs_tests rf_gl_tests)

if(TARGET rf_perf)
    add_test(NAME rf_perf_smoke COMMAND rf_perf --sprites 8 --warmup 1 --samples 2)
    set_tests_properties(
        rf_perf_smoke
        PROPERTIES
            ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1"
            PASS_REGULAR_EXPRESSION "scenes_reported best realistic"
            TIMEOUT 180)
    add_dependencies(rf_tests rf_perf)
endif()
