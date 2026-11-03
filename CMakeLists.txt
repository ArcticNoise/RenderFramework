cmake_minimum_required(VERSION 3.24)

project(RenderFramework VERSION 0.1.0 LANGUAGES CXX)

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

add_library(Rendering.Core STATIC src/core/module_info.cpp)
add_library(Rendering.ECS STATIC src/ecs/module_info.cpp)
add_library(Rendering.Backend.OpenGL STATIC src/gl/module_info.cpp)

foreach(target Rendering.Core Rendering.ECS Rendering.Backend.OpenGL)
    target_include_directories(${target} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(${target} PRIVATE rf_warnings)
    target_compile_features(${target} PUBLIC cxx_std_20)
endforeach()

target_link_libraries(Rendering.ECS PUBLIC Rendering.Core)
target_link_libraries(Rendering.Backend.OpenGL PUBLIC Rendering.Core)

# The submodule is private. Its CMake target name is confirmed when it is
# checked out. Until then the skeleton links nothing from ECSFramework.
set(RF_ECS_TARGET "" CACHE STRING "CMake target defined by third_party/ECSFramework")
set(RF_ECS_FRAMEWORK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ECSFramework")
if(EXISTS "${RF_ECS_FRAMEWORK_DIR}/CMakeLists.txt")
    add_subdirectory("${RF_ECS_FRAMEWORK_DIR}" "${CMAKE_BINARY_DIR}/third_party/ECSFramework")
    if(RF_ECS_TARGET STREQUAL "")
        if(TARGET ECSFramework)
            set(RF_ECS_TARGET ECSFramework)
        elseif(TARGET ecs)
            set(RF_ECS_TARGET ecs)
        elseif(TARGET ecs_framework)
            set(RF_ECS_TARGET ecs_framework)
        else()
            message(FATAL_ERROR
                "third_party/ECSFramework did not define ECSFramework, ecs, or ecs_framework. "
                "Set -DRF_ECS_TARGET=<target> and reconfigure.")
        endif()
    endif()
    if(NOT TARGET ${RF_ECS_TARGET})
        message(FATAL_ERROR "RF_ECS_TARGET='${RF_ECS_TARGET}' is not a CMake target")
    endif()
    target_link_libraries(Rendering.ECS PUBLIC ${RF_ECS_TARGET})
else()
    message(STATUS
        "ECSFramework is not checked out at third_party/ECSFramework. "
        "Rendering.ECS links only Rendering.Core until the submodule pin is recorded.")
endif()

include(CTest)
if(BUILD_TESTING)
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
    add_subdirectory(tests)
endif()
