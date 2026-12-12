# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

cmake_minimum_required(VERSION 3.16)

project(ouroboros
    VERSION 2.0.1
    LANGUAGES CXX
    DESCRIPTION "Bounded-memory rings for acquisition, IPC, and embedded transfer"
)

option(OUROBOROS_BUILD_EXAMPLES "Build examples" OFF)
option(OUROBOROS_BUILD_BENCHMARKS "Build benchmarks" OFF)
option(OUROBOROS_BUILD_FUZZ "Build fuzz tests" OFF)
option(OUROBOROS_BUILD_QUALIFICATION "Build endurance and footprint programs" OFF)
option(OUROBOROS_ENABLE_SANITIZERS "Enable ASan and UBSan" OFF)
option(OUROBOROS_ENABLE_TSAN "Enable ThreadSanitizer" OFF)

add_library(ouroboros INTERFACE)
add_library(ouroboros::ouroboros ALIAS ouroboros)
target_include_directories(ouroboros INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(ouroboros INTERFACE cxx_std_20)

if(OUROBOROS_ENABLE_SANITIZERS AND OUROBOROS_ENABLE_TSAN)
    message(FATAL_ERROR "ASan/UBSan and TSan cannot be combined")
endif()
if(OUROBOROS_ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address,undefined)
endif()
if(OUROBOROS_ENABLE_TSAN)
    add_compile_options(-fsanitize=thread -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=thread)
    # GCC's TSan aborts on a high-entropy mapping before main. Discovery and
    # ctest both execute through this launcher so the binary is actually run.
    set(CMAKE_CROSSCOMPILING_EMULATOR "${CMAKE_CURRENT_SOURCE_DIR}/tools/tsan_launcher.sh")
endif()

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    enable_testing()
    add_subdirectory(test)
    # test/ returns before defining GTest when the submodule is absent.
    # The release archive is that configure: it installs headers and must not
    # require GoogleTest.
    if(TARGET GTest::gtest_main)
        add_subdirectory(tests)
    endif()

    if(OUROBOROS_BUILD_EXAMPLES)
        add_subdirectory(examples)
    endif()

    if(OUROBOROS_BUILD_BENCHMARKS)
        add_subdirectory(bench)
    endif()

    if(OUROBOROS_BUILD_FUZZ)
        add_subdirectory(test/fuzz)
    endif()

    if(OUROBOROS_BUILD_QUALIFICATION)
        add_subdirectory(qualification)
    endif()
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
install(TARGETS ouroboros EXPORT ouroborosTargets COMPONENT ouroboros)
install(DIRECTORY include/ouroboros DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} COMPONENT ouroboros)
install(EXPORT ouroborosTargets
    FILE ouroborosTargets.cmake
    NAMESPACE ouroboros::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ouroboros
    COMPONENT ouroboros
)
configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/ouroborosConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/ouroborosConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ouroboros
)
# Header-only. The package must be found by a 32-bit consumer after a 64-bit
# install. SameMajorVersion is unchanged: a 2.x request still accepts this tree.
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/ouroborosConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
    ARCH_INDEPENDENT
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/ouroborosConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/ouroborosConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ouroboros
    COMPONENT ouroboros
)
install(FILES LICENSE README.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/ouroboros COMPONENT ouroboros)
