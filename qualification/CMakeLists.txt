# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

find_package(Threads REQUIRED)

add_executable(ouroboros_endurance endurance.cpp)
target_link_libraries(ouroboros_endurance PRIVATE ouroboros::ouroboros Threads::Threads)
target_compile_features(ouroboros_endurance PRIVATE cxx_std_20)
target_compile_options(ouroboros_endurance PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_executable(ouroboros_footprint footprint.cpp)
target_link_libraries(ouroboros_footprint PRIVATE ouroboros::ouroboros)
target_compile_features(ouroboros_footprint PRIVATE cxx_std_20)
target_compile_options(ouroboros_footprint PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_library(ouroboros_instantiate OBJECT ../tools/instantiate.cpp)
target_link_libraries(ouroboros_instantiate PRIVATE ouroboros::ouroboros)
target_compile_features(ouroboros_instantiate PRIVATE cxx_std_20)
target_compile_options(ouroboros_instantiate PRIVATE -fno-exceptions -fno-rtti -Wall -Wextra -Werror)
