cmake_minimum_required(VERSION 3.24)

project(RenderFramework VERSION 0.1.0 LANGUAGES CXX)

if(PROJECT_IS_TOP_LEVEL AND EXISTS "${CMAKE_SOURCE_DIR}/.git")
    execute_process(
        COMMAND git config core.hooksPath tools/githooks
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    )
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Exceptions and RTTI are off for the whole build, including GoogleTest.
# A second /EHsc or /GR on MSVC becomes an error under /WX, so the defaults are
# replaced once here instead of appended per target.
if(MSVC)
    string(REGEX REPLACE "/EHsc" "/EHs-c-" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    string(REGEX REPLACE "/GR($| )" "/GR-\\1" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
endif()

add_library(rf_warnings INTERFACE)
if(MSVC)
    target_compile_options(rf_warnings INTERFACE /W4 /WX /permissive- /Zc:__cplusplus /fp:precise)
else()
    target_compile_options(
        rf_warnings
        INTERFACE
            -Wall
            -Wextra
            -Wpedantic
            -Werror
            -fno-exceptions
            -fno-rtti
            -fno-fast-math)
endif()

find_package(Threads REQUIRED)

add_library(Rendering.Core STATIC
    src/core/build_commands.cpp
    src/core/camera_matrices.cpp
    src/core/device.cpp
    src/core/frame_ring.cpp
    src/core/command_stream.cpp
    src/core/module_info.cpp
    src/core/render_scene.cpp)
add_library(Rendering.ECS STATIC
    src/ecs/extract.cpp
    src/ecs/extract_sprites.cpp
    src/ecs/module_info.cpp)
set(RF_GL_PLATFORM_SOURCES
    src/gl/generated/gl_functions.cpp
    src/gl/gl_device.cpp
    src/gl/sprite_submit.cpp
    src/gl/platform/event_queue.cpp
    src/gl/platform/gl_context.cpp
    src/gl/platform/gl_version.cpp
    src/gl/platform/utf8.cpp
    src/gl/platform/window.cpp)
if(WIN32)
    list(APPEND RF_GL_PLATFORM_SOURCES
        src/gl/platform/gl_context_win32.cpp
        src/gl/platform/window_win32.cpp)
elseif(UNIX)
    list(APPEND RF_GL_PLATFORM_SOURCES
        src/gl/platform/gl_context_x11.cpp
        src/gl/platform/window_x11.cpp
        src/gl/platform/x11_error.cpp)
else()
    message(FATAL_ERROR "Rendering.Backend.OpenGL has no window for this platform")
endif()

add_library(Rendering.Backend.OpenGL STATIC src/gl/module_info.cpp ${RF_GL_PLATFORM_SOURCES})

foreach(target Rendering.Core Rendering.ECS Rendering.Backend.OpenGL)
    target_include_directories(${target} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(${target} PRIVATE rf_warnings)
    target_compile_features(${target} PUBLIC cxx_std_20)
endforeach()

target_include_directories(Rendering.Backend.OpenGL PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/gl)

target_link_libraries(Rendering.Core PUBLIC Threads::Threads)
target_link_libraries(Rendering.ECS PUBLIC Rendering.Core)
target_link_libraries(Rendering.Backend.OpenGL PUBLIC Rendering.Core)
if(WIN32)
    find_package(OpenGL REQUIRED)
    target_link_libraries(Rendering.Backend.OpenGL PUBLIC user32 gdi32 OpenGL::GL)
elseif(UNIX)
    find_package(X11 REQUIRED)
    find_package(OpenGL REQUIRED)
    target_link_libraries(Rendering.Backend.OpenGL PUBLIC X11::X11 OpenGL::GL)
endif()

# Pin a739570b36535030a8b6eadec13f26767a5c1464. The alias is created by that
# project's CMakeLists. A missing checkout fails configure.
set(RF_ECS_FRAMEWORK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ECSFramework")
set(ECS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ECS_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(ECS_BUILD_CODEGEN OFF CACHE BOOL "" FORCE)
set(ECS_BUILD_BENCH OFF CACHE BOOL "" FORCE)
add_subdirectory("${RF_ECS_FRAMEWORK_DIR}" "${CMAKE_BINARY_DIR}/third_party/ECSFramework")
if(NOT TARGET ECSFramework::ECSFramework)
    message(FATAL_ERROR "third_party/ECSFramework did not define ECSFramework::ECSFramework")
endif()
target_link_libraries(Rendering.ECS PUBLIC ECSFramework::ECSFramework)

# Times extract, build_commands, and submit from outside the libraries.
option(RF_BUILD_PERF "Build the rf_perf harness" ON)
if(RF_BUILD_PERF)
    add_executable(rf_perf perf/rf_perf.cpp)
    target_link_libraries(rf_perf PRIVATE Rendering.ECS Rendering.Backend.OpenGL rf_warnings)
    target_include_directories(rf_perf PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/gl")
    target_compile_features(rf_perf PRIVATE cxx_std_20)
endif()

option(RF_BUILD_TESTS "Build unit tests" ${PROJECT_IS_TOP_LEVEL})
if(RF_BUILD_TESTS)
    cmake_policy(SET CMP0135 NEW)
    include(FetchContent)
    set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
        URL_HASH SHA256=7b42b4d6ed48810c5362c265a17faebe90dc2373c885e5216439d37927f02926
    )
    FetchContent_MakeAvailable(googletest)
    if(TARGET gtest)
        target_compile_definitions(gtest PUBLIC GTEST_HAS_RTTI=0 GTEST_HAS_EXCEPTIONS=0)
        if(MSVC)
            target_compile_options(gtest PRIVATE /w)
        else()
            target_compile_options(gtest PRIVATE -fno-exceptions -fno-rtti -w)
        endif()
    endif()
    if(TARGET gtest_main)
        if(MSVC)
            target_compile_options(gtest_main PRIVATE /w)
        else()
            target_compile_options(gtest_main PRIVATE -fno-exceptions -fno-rtti -w)
        endif()
    endif()
    enable_testing()
    add_subdirectory(tests)
endif()
