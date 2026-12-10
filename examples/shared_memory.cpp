// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "ouroboros/spsc_queue.hpp"

#include <sys/mman.h>
#include <unistd.h>

#include <cstdint>
#include <iostream>

int main()
{
    using view = ouroboros::spsc_view<std::uint32_t>;
    const std::size_t bytes = view::bytes_required(16);
    const int fd = memfd_create("ouroboros-example", 0);
    if (fd < 0 || ftruncate(fd, static_cast<off_t>(bytes)) != 0)
    {
        return 1;
    }
    void* first = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    void* second = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (first == MAP_FAILED || second == MAP_FAILED || first == second)
    {
        return 1;
    }
    view writer;
    view reader;
    if (view::init(first, bytes, 16, &writer) != ouroboros::status::k_ok ||
        view::attach(second, bytes, &reader) != ouroboros::status::k_ok ||
        writer.push(1234) != ouroboros::status::k_ok)
    {
        return 1;
    }
    std::uint32_t value = 0;
    if (reader.pop(value) != ouroboros::status::k_ok || value != 1234)
    {
        return 1;
    }
    munmap(first, bytes);
    munmap(second, bytes);
    close(fd);
    std::cout << "shared_memory 1234\n";
    return 0;
}
