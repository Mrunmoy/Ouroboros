# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

find_package(Threads REQUIRED)

set(OUROBOROS_EXAMPLES
    basic_spsc
    basic_mpsc
    basic_spmc
    byte_stream
    bulk_transfer
    zero_copy
    contiguous_reservation
    wraparound
    partial_commit
    external_storage
    runtime_capacity
    dma_receive
    dma_transmit
    dma_cancel
    isr_to_main
    isr_to_task
    descriptor_queue
    shared_memory
    circular_history
    pretrigger
    backpressure
    freertos_queue
    threadx_queue
    zephyr_queue
    superloop
)

foreach(name ${OUROBOROS_EXAMPLES})
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE ouroboros::ouroboros Threads::Threads)
    target_compile_features(${name} PRIVATE cxx_std_20)
    target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME example_${name} COMMAND ${name})
endforeach()
