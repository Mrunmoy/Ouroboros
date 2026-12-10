// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/circular_history.hpp"
#include "ouroboros/mpsc_queue.hpp"
#include "ouroboros/spmc_queue.hpp"
#include "ouroboros/spsc_queue.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace
{

struct record
{
    std::uint64_t sequence;
    std::uint64_t checksum;
};

record make_record(std::uint64_t sequence)
{
    return record{sequence, sequence * 0x9E3779B185EBCA87ull};
}

struct counters
{
    std::atomic<std::uint64_t> delivered{0};
    std::atomic<std::uint64_t> rejected{0};
    std::atomic<std::uint64_t> unexpected{0};
    std::atomic<std::uint64_t> integrity{0};
    std::atomic<std::uint64_t> ordering{0};
    std::atomic<std::uint64_t> rollovers{0};
    std::atomic<std::uint64_t> reservation_failures{0};
};

std::uint64_t rss_kb()
{
    std::ifstream status("/proc/self/status");
    std::string key;
    std::uint64_t value = 0;
    std::string unit;
    while (status >> key >> value >> unit)
    {
        if (key == "VmRSS:")
        {
            return value;
        }
    }
    return 0;
}

void log_line(std::ofstream& out, const counters& counts,
              std::chrono::steady_clock::time_point start)
{
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start);
    out << elapsed.count() << " delivered=" << counts.delivered.load()
        << " rejected=" << counts.rejected.load() << " unexpected=" << counts.unexpected.load()
        << " integrity=" << counts.integrity.load() << " ordering=" << counts.ordering.load()
        << " rollovers=" << counts.rollovers.load() << " rss_kb=" << rss_kb() << "\n";
    out.flush();
}

void run_spsc(std::uint64_t seconds, bool overload, counters& counts, std::ofstream& log)
{
    ouroboros::spsc_inline<record, 1024> ring;
    std::atomic<bool> stop{false};
    const auto start = std::chrono::steady_clock::now();
    const auto deadline = start + std::chrono::seconds(seconds);
    const auto overload_at = start + std::chrono::seconds(seconds * 3 / 4);

    std::thread producer(
        [&]
        {
            std::uint64_t sequence = 0;
            std::uint64_t previous_high = 0;
            while (!stop.load(std::memory_order_acquire))
            {
                const bool dropping = overload && std::chrono::steady_clock::now() >= overload_at;
                ouroboros::spsc_inline<record, 1024>::write_reservation reservation;
                const ouroboros::status claimed = ring.reserve_write(1, &reservation);
                if (claimed == ouroboros::status::k_full)
                {
                    if (dropping)
                    {
                        counts.rejected.fetch_add(1, std::memory_order_relaxed);
                        ++sequence;
                    }
                    else
                    {
                        std::this_thread::yield();
                    }
                    continue;
                }
                if (claimed != ouroboros::status::k_ok)
                {
                    counts.reservation_failures.fetch_add(1, std::memory_order_relaxed);
                    counts.unexpected.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                reservation.spans().first.data[0] = make_record(sequence);
                if (reservation.commit(1) != ouroboros::status::k_ok)
                {
                    counts.unexpected.fetch_add(1, std::memory_order_relaxed);
                }
                if ((sequence >> 32) != previous_high)
                {
                    previous_high = sequence >> 32;
                    if (previous_high != 0)
                    {
                        counts.rollovers.fetch_add(1, std::memory_order_relaxed);
                    }
                }
                ++sequence;
            }
        });

    std::uint64_t expect = 0;
    bool have = false;
    auto next_log = start + std::chrono::seconds(60);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (overload && std::chrono::steady_clock::now() >= overload_at)
        {
            std::this_thread::sleep_for(std::chrono::microseconds(50));
        }
        record item{};
        const ouroboros::status status = ring.pop(item);
        if (status == ouroboros::status::k_empty)
        {
            std::this_thread::yield();
        }
        else if (status != ouroboros::status::k_ok ||
                 item.checksum != make_record(item.sequence).checksum)
        {
            counts.integrity.fetch_add(1, std::memory_order_relaxed);
            counts.unexpected.fetch_add(1, std::memory_order_relaxed);
        }
        else
        {
            if (have && item.sequence <= expect)
            {
                counts.ordering.fetch_add(1, std::memory_order_relaxed);
                counts.unexpected.fetch_add(1, std::memory_order_relaxed);
            }
            expect = item.sequence;
            have = true;
            counts.delivered.fetch_add(1, std::memory_order_relaxed);
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= next_log)
        {
            log_line(log, counts, start);
            next_log = now + std::chrono::seconds(60);
        }
    }
    stop.store(true, std::memory_order_release);
    producer.join();
    record item{};
    while (ring.pop(item) == ouroboros::status::k_ok)
    {
        if (item.checksum != make_record(item.sequence).checksum)
        {
            counts.integrity.fetch_add(1, std::memory_order_relaxed);
        }
        else
        {
            counts.delivered.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

void run_mpsc(std::uint64_t seconds, counters& counts, std::ofstream& log)
{
    ouroboros::mpsc_inline<std::uint32_t, 1024> ring;
    std::atomic<bool> stop{false};
    const auto start = std::chrono::steady_clock::now();
    std::vector<std::thread> producers;
    for (int index = 0; index < 4; ++index)
    {
        producers.emplace_back(
            [&, index]
            {
                std::uint32_t value = static_cast<std::uint32_t>(index);
                while (!stop.load(std::memory_order_acquire))
                {
                    const ouroboros::status status = ring.push(value);
                    if (status == ouroboros::status::k_full ||
                        status == ouroboros::status::k_contention)
                    {
                        counts.rejected.fetch_add(1, std::memory_order_relaxed);
                        std::this_thread::yield();
                        continue;
                    }
                    if (status != ouroboros::status::k_ok)
                    {
                        counts.unexpected.fetch_add(1, std::memory_order_relaxed);
                    }
                    value += 4u;
                }
            });
    }
    auto next_log = start + std::chrono::seconds(60);
    const auto deadline = start + std::chrono::seconds(seconds);
    while (std::chrono::steady_clock::now() < deadline)
    {
        std::uint32_t value = 0;
        const ouroboros::status status = ring.pop(value);
        if (status == ouroboros::status::k_ok)
        {
            counts.delivered.fetch_add(1, std::memory_order_relaxed);
        }
        else if (status != ouroboros::status::k_empty)
        {
            counts.unexpected.fetch_add(1, std::memory_order_relaxed);
        }
        if (std::chrono::steady_clock::now() >= next_log)
        {
            log_line(log, counts, start);
            next_log = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        }
    }
    stop.store(true, std::memory_order_release);
    for (std::thread& producer : producers)
    {
        producer.join();
    }
    std::uint32_t value = 0;
    while (ring.pop(value) == ouroboros::status::k_ok)
    {
        counts.delivered.fetch_add(1, std::memory_order_relaxed);
    }
}

void run_spmc(std::uint64_t seconds, counters& counts, std::ofstream& log)
{
    ouroboros::spmc_inline<std::uint32_t, 1024> ring;
    std::atomic<bool> stop{false};
    const auto start = std::chrono::steady_clock::now();
    std::thread producer(
        [&]
        {
            std::uint32_t value = 0;
            while (!stop.load(std::memory_order_acquire))
            {
                const ouroboros::status status = ring.push(value);
                if (status == ouroboros::status::k_full)
                {
                    counts.rejected.fetch_add(1, std::memory_order_relaxed);
                    std::this_thread::yield();
                    continue;
                }
                if (status != ouroboros::status::k_ok)
                {
                    counts.unexpected.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                ++value;
            }
        });
    std::vector<std::thread> consumers;
    for (int index = 0; index < 4; ++index)
    {
        consumers.emplace_back(
            [&]
            {
                while (!stop.load(std::memory_order_acquire))
                {
                    std::uint32_t value = 0;
                    const ouroboros::status status = ring.pop(value);
                    if (status == ouroboros::status::k_ok)
                    {
                        counts.delivered.fetch_add(1, std::memory_order_relaxed);
                    }
                    else if (status == ouroboros::status::k_empty ||
                             status == ouroboros::status::k_contention)
                    {
                        std::this_thread::yield();
                    }
                    else
                    {
                        counts.unexpected.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            });
    }
    const auto deadline = start + std::chrono::seconds(seconds);
    auto next_log = start + std::chrono::seconds(60);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (std::chrono::steady_clock::now() >= next_log)
        {
            log_line(log, counts, start);
            next_log = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    stop.store(true, std::memory_order_release);
    producer.join();
    for (std::thread& consumer : consumers)
    {
        consumer.join();
    }
    std::uint32_t value = 0;
    while (ring.pop(value) == ouroboros::status::k_ok)
    {
        counts.delivered.fetch_add(1, std::memory_order_relaxed);
    }
}

void run_history(std::uint64_t seconds, counters& counts, std::ofstream& log)
{
    ouroboros::circular_history<std::uint32_t, 1024> history;
    const auto start = std::chrono::steady_clock::now();
    const auto deadline = start + std::chrono::seconds(seconds);
    auto next_log = start + std::chrono::seconds(60);
    std::uint32_t sample = 0;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (history.write(sample) != ouroboros::status::k_ok)
        {
            counts.unexpected.fetch_add(1, std::memory_order_relaxed);
        }
        else
        {
            counts.delivered.fetch_add(1, std::memory_order_relaxed);
        }
        if ((sample % 100000u) == 0)
        {
            ouroboros::circular_history<std::uint32_t, 1024>::snapshot snapshot;
            if (history.pin(&snapshot) != ouroboros::status::k_ok)
            {
                counts.reservation_failures.fetch_add(1, std::memory_order_relaxed);
            }
            else if (snapshot.release() != ouroboros::status::k_ok)
            {
                counts.unexpected.fetch_add(1, std::memory_order_relaxed);
            }
        }
        ++sample;
        if (sample == 0)
        {
            counts.rollovers.fetch_add(1, std::memory_order_relaxed);
        }
        if (std::chrono::steady_clock::now() >= next_log)
        {
            log_line(log, counts, start);
            next_log = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        }
    }
}

} // namespace

int main(int argc, char** argv)
{
    std::string mode = "spsc";
    std::uint64_t seconds = 30;
    bool overload = false;
    std::string output = "endurance.log";
    for (int index = 1; index < argc; ++index)
    {
        const std::string arg = argv[index];
        if (arg == "--mode" && index + 1 < argc)
        {
            mode = argv[++index];
        }
        else if (arg == "--seconds" && index + 1 < argc)
        {
            seconds = std::strtoull(argv[++index], nullptr, 10);
        }
        else if (arg == "--overload")
        {
            overload = true;
        }
        else if (arg == "--output" && index + 1 < argc)
        {
            output = argv[++index];
        }
        else
        {
            std::cerr << "usage: ouroboros_endurance --mode spsc|mpsc|spmc|history "
                         "--seconds N [--overload] --output path\n";
            return 2;
        }
    }

    counters counts;
    std::ofstream log(output);
    if (!log)
    {
        std::cerr << "cannot open " << output << "\n";
        return 1;
    }
    const auto wall_start = std::chrono::steady_clock::now();
    log << "mode=" << mode << " seconds=" << seconds << " overload=" << overload << "\n";
    if (mode == "spsc")
    {
        run_spsc(seconds, overload, counts, log);
    }
    else if (mode == "mpsc")
    {
        run_mpsc(seconds, counts, log);
    }
    else if (mode == "spmc")
    {
        run_spmc(seconds, counts, log);
    }
    else if (mode == "history")
    {
        run_history(seconds, counts, log);
    }
    else
    {
        std::cerr << "unknown mode\n";
        return 2;
    }
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - wall_start);
    log << "final delivered=" << counts.delivered.load() << " rejected=" << counts.rejected.load()
        << " unexpected=" << counts.unexpected.load() << " integrity=" << counts.integrity.load()
        << " ordering=" << counts.ordering.load() << " rollovers=" << counts.rollovers.load()
        << " reservation_failures=" << counts.reservation_failures.load()
        << " elapsed_ms=" << elapsed.count() << " rss_kb=" << rss_kb() << "\n";
    log.flush();
    std::cout << mode << " delivered=" << counts.delivered.load()
              << " rejected=" << counts.rejected.load()
              << " unexpected=" << counts.unexpected.load() << " elapsed_ms=" << elapsed.count()
              << "\n";
    return counts.unexpected.load() == 0 ? 0 : 1;
}
