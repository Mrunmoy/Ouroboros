// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/mpsc_queue.hpp"
#include "ouroboros/spmc_queue.hpp"
#include "ouroboros/spsc_queue.hpp"

#include <benchmark/benchmark.h>

#include <cstdint>

namespace
{

void spsc_copy(benchmark::State& state)
{
    ouroboros::spsc_inline<std::uint64_t, 4096> ring;
    std::uint64_t value = 0;
    std::uint64_t out = 0;
    for (auto _ : state)
    {
        if (ring.push(value) == ouroboros::status::k_ok)
        {
            benchmark::DoNotOptimize(value);
        }
        if (ring.pop(out) == ouroboros::status::k_ok)
        {
            benchmark::DoNotOptimize(out);
        }
        ++value;
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * 2);
}

void spsc_zero_copy(benchmark::State& state)
{
    ouroboros::spsc_inline<std::uint64_t, 4096> ring;
    std::uint64_t value = 0;
    for (auto _ : state)
    {
        ouroboros::spsc_inline<std::uint64_t, 4096>::write_reservation writer;
        if (ring.reserve_write(1, &writer) == ouroboros::status::k_ok)
        {
            writer.spans().first.data[0] = value;
            benchmark::DoNotOptimize(writer.commit(1));
        }
        ouroboros::spsc_inline<std::uint64_t, 4096>::read_reservation reader;
        if (ring.reserve_read(1, &reader) == ouroboros::status::k_ok)
        {
            benchmark::DoNotOptimize(reader.spans().first.data[0]);
            benchmark::DoNotOptimize(reader.release(1));
        }
        ++value;
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * 2);
}

void mpsc_copy(benchmark::State& state)
{
    ouroboros::mpsc_inline<std::uint64_t, 4096> ring;
    std::uint64_t value = 0;
    std::uint64_t out = 0;
    for (auto _ : state)
    {
        benchmark::DoNotOptimize(ring.push(value));
        benchmark::DoNotOptimize(ring.pop(out));
        ++value;
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * 2);
}

void spmc_copy(benchmark::State& state)
{
    ouroboros::spmc_inline<std::uint64_t, 4096> ring;
    std::uint64_t value = 0;
    std::uint64_t out = 0;
    for (auto _ : state)
    {
        benchmark::DoNotOptimize(ring.push(value));
        benchmark::DoNotOptimize(ring.pop(out));
        ++value;
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * 2);
}

} // namespace

BENCHMARK(spsc_copy);
BENCHMARK(spsc_zero_copy);
BENCHMARK(mpsc_copy);
BENCHMARK(spmc_copy);
BENCHMARK_MAIN();
