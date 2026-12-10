# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

find_package(Threads REQUIRED)

set(OUROBOROS_QUALIFICATION_SOURCES
    test_qualification.cpp
    test_regression.cpp
    test_daq.cpp
)
if(UNIX)
    list(APPEND OUROBOROS_QUALIFICATION_SOURCES test_shared.cpp)
endif()

add_executable(ouroboros_qualification ${OUROBOROS_QUALIFICATION_SOURCES})
target_link_libraries(ouroboros_qualification PRIVATE ouroboros GTest::gtest_main Threads::Threads)
target_compile_features(ouroboros_qualification PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(ouroboros_qualification PRIVATE /W4 /permissive-)
else()
    target_compile_options(ouroboros_qualification PRIVATE
        -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
    )
endif()

include(GoogleTest)
gtest_discover_tests(ouroboros_qualification)
