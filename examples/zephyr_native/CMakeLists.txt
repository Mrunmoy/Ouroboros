# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
#
# Zephyr application. Host CMake presets skip this directory.
#   ZEPHYR_BASE=/path/to/zephyr ZEPHYR_TOOLCHAIN_VARIANT=host \
#   west build -b native_sim/native/64 examples/zephyr_native -d build/zephyr

if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    return()
endif()

cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(ouroboros_zephyr LANGUAGES C CXX)

target_sources(app PRIVATE src/main.cpp)
target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../include)
target_compile_options(app PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=c++20 -fno-exceptions -fno-rtti -Wall -Wextra -Werror>)
