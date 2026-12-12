# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

cmake_minimum_required(VERSION 3.16)
project(ouroboros_package_consumer LANGUAGES CXX)

set(OUROBOROS_REQUEST "2.0.0" CACHE STRING "Version requested from the installed package")
find_package(ouroboros ${OUROBOROS_REQUEST} CONFIG REQUIRED)

if(OUROBOROS_OBJECT_ONLY)
    add_library(package_consumer OBJECT main.cpp)
    target_compile_definitions(package_consumer PRIVATE OUROBOROS_OBJECT_ONLY)
else()
    add_executable(package_consumer main.cpp)
endif()
target_link_libraries(package_consumer PRIVATE ouroboros::ouroboros)
target_compile_features(package_consumer PRIVATE cxx_std_20)
