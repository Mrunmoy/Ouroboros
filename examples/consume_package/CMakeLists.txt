# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

cmake_minimum_required(VERSION 3.16)
project(consume_ouroboros LANGUAGES CXX)
find_package(ouroboros CONFIG REQUIRED)
add_executable(consume_ouroboros main.cpp)
target_link_libraries(consume_ouroboros PRIVATE ouroboros::ouroboros)
target_compile_features(consume_ouroboros PRIVATE cxx_std_20)
