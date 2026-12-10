# Performance and footprint

Measured on this workstation on 2026-12-10. The machine had CPU scaling enabled and a load average near 12 while the benchmark ran, so the times are noisy. They are desktop times. They are not Cortex-M, Cortex-R, or Cortex-A cycle counts, and they are not a DMA measurement.

`./tools/build.sh benchmark` writes `build/bench-host/footprint.txt`, `build/bench-host/code_size.txt`, and `build/bench-host/results.json`.

## Host throughput

Google Benchmark, `-O3`, one `uint64_t` per operation, capacity 4096. One iteration pushes one value and pops one value. `items_per_second` counts the push and the pop as two items.

| Benchmark | Time / iteration | Items / second |
|---|---:|---:|
| `spsc_copy` | 5.80 ns | 345.1M |
| `spsc_zero_copy` | 9.66 ns | 207.0M |
| `mpsc_copy` | 12.9 ns | 155.5M |
| `spmc_copy` | 13.4 ns | 149.1M |

Zero-copy is slower than copy for an 8-byte element. The reservation updates the producer or consumer cursors and builds spans. That bookkeeping is larger than copying eight bytes. The result stands. A larger payload would change the balance, and this run did not measure one.

MPSC and SPMC are slower than SPSC. They take a claim under contention handling even when this process has one thread. That matches the contract: they are not wait-free.

## Comparisons that were not executed

Boost.Lockfree is not installed on this machine. A comparison against `boost::lockfree::spsc_queue` was not executed.

FreeRTOS stream buffers and Zephyr message queues were not timed against these rings. Both block through a scheduler. A wait-free SPSC transfer does not. Putting them in one table would report scheduling delay as buffer cost. The FreeRTOS, ThreadX, and Zephyr runs in [QUALIFICATION.md](QUALIFICATION.md) check that 100 values arrive in order. They are not throughput results.

## Storage

`ouroboros_footprint`, host `sizeof`. Overhead is storage minus the payload array.

| Object | Storage | Payload | Overhead |
|---|---:|---:|---:|
| SPSC compact `uint8_t`, 256 | 316 | 256 | 60 |
| SPSC isolated `uint8_t`, 256 | 448 | 256 | 192 |
| SPSC compact `uint32_t`, 1024 | 4156 | 4096 | 60 |
| SPSC isolated `uint32_t`, 1024 | 4288 | 4096 | 192 |
| MPSC compact `uint32_t`, 256 | 2056 | 1024 | 1032 |
| MPSC isolated `uint32_t`, 256 | 2176 | 1024 | 1152 |
| SPMC isolated `uint32_t`, 256 | 2176 | 1024 | 1152 |
| History `uint32_t`, 256 | 1048 | 1024 | 24 |
| SPSC compact control | 60 |  |  |
| SPSC isolated control | 192 |  |  |
| External SPSC `uint32_t`, 1024 | 4288 |  |  |
| MPSC slot | 8 |  |  |

Isolated layout costs 192 bytes of control instead of 60. That is the cache-line padding. MPSC and SPMC carry a sequence word per slot, which is why a 256-element ring of `uint32_t` has about a kilobyte of overhead.

## Code size

Host size harness (`ouroboros_size`, `-Os`): text 1796, data 592, bss 8. The harness contains several instantiations, so this is not the size of one ring.

Freestanding Arm GCC 12.3.1, compact `single_context`, `-Os`:

| CPU | Text |
|---|---:|
| Cortex-M0 | 380 |
| Cortex-M4 | 384 |
| Cortex-M7 | 384 |
| Cortex-R5 | 384 |
| Cortex-A9 (`-marm`) | 656 |

The Cortex-M4 instantiation has no heap, exception, or RTTI symbols (`tools/check_no_alloc.py`). These are object sizes, not a linked firmware image.
