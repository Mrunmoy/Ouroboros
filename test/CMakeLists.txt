# Owns googletest and all test targets.
#
# If it hasn't been cloned, print a helpful message and skip.

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/googletest/CMakeLists.txt")
    message(STATUS "ouroboros: test/vendor/googletest not found, skipping tests. "
                   "Run: git submodule update --init --recursive")
    return()
endif()

set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
add_subdirectory(vendor/googletest)

find_package(Threads REQUIRED)

add_executable(ringbuffer_tests
    PodRingBufferTest.cpp
    StructRingBufferTest.cpp
    ByteRingBufferTest.cpp
    BoundaryTest.cpp
    ConcurrentTest.cpp
    MpscRingBufferTest.cpp
    SpmcRingBufferTest.cpp
    CapacityOneDefectTest.cpp
)
target_link_libraries(ringbuffer_tests PRIVATE ouroboros GTest::gtest_main Threads::Threads)

include(GoogleTest)
gtest_discover_tests(ringbuffer_tests)
