# Ouroboros

![Ouroboros banner](assets/banner.png)

[![CI](https://github.com/Mrunmoy/Ouroboros/actions/workflows/ci.yml/badge.svg)](https://github.com/Mrunmoy/Ouroboros/actions/workflows/ci.yml)
[![Coverage](https://img.shields.io/endpoint?url=https://mrunmoy.github.io/Ouroboros/badges/coverage.json)](https://mrunmoy.github.io/Ouroboros/coverage/)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Dashboard](https://img.shields.io/badge/Dashboard-Live-darkblue?style=flat)](https://mrunmoy.github.io/Ouroboros/)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](docs/CODING_STANDARD.md)
[![Platforms](https://img.shields.io/badge/platforms-Linux%20%7C%20ARM%20%7C%20AArch64-lightgrey.svg)](docs/ENGINEERING_JOURNAL.md)

Ouroboros is a header-only, bounded-memory buffering library for acquisition, peripheral transfer, and pointer-free shared memory. It is not an allocator, scheduler, IPC stack, DMA driver, or storage system. It has no required dependency on another Elysium library or on an RTOS.

The public API is C++20, version 2.0.1. The tagged v1.0.0 release and its camelCase headers are not this API. That tag has not been moved. v2.0.0 remains the first C++20 release.

## Variants

| Type | Role | Progress |
|---|---|---|
| `spsc_inline` / `spsc_view` / `byte_ring` | One producer, one consumer. Primary acquisition path | Wait-free for that pair on the copy and reserve paths. Not wait-free if a second participant or a concurrent `reset` is added |
| `mpsc_inline` | Several producers, one consumer | Not lock-free. A producer preempted after claim and before publish blocks that prefix. Retries stop at `k_max_retries` |
| `spmc_inline` | One producer, several consumers. Work distribution, not broadcast | Not lock-free. A consumer preempted after claim and before release holds that one slot |
| `circular_history` | Pre-trigger sample history | Not a FIFO. One writer and one snapshot. Unpinned history overwrites the oldest sample |

There is no MPMC queue and no variable-length record queue. A large payload is a fixed-size descriptor referring to memory the caller owns.

The buffering, reservation, and ownership rules Aether should rely on are in [docs/CONTRACTS.md](docs/CONTRACTS.md). Host, sanitizer, emulator, and RTOS-port results are in [docs/QUALIFICATION.md](docs/QUALIFICATION.md). The four eight-hour runs, and the difference between a FIFO delivery, a history write, and a backpressure rejection, are in [docs/ENDURANCE.md](docs/ENDURANCE.md). Throughput and footprint are in [docs/PERFORMANCE.md](docs/PERFORMANCE.md).

## Ownership

Ordinary rings keep unread data when they are full. `push` and `reserve_write` return `k_full`. They do not overwrite.

Zero-copy SPSC has one write reservation and one read reservation:

1. Producer: `reserve_write`, fill the spans, `commit`.
2. Consumer: `reserve_read`, use the spans, `release`.

`commit` and `release` may be partial. `cancel` returns an unpublished or unreleased software reservation. After `mark_external()`, cancel does not recycle the memory. The caller must `complete_after_quiesce` only once the device is idle. Destroying an external reservation latches `k_device_owned` until `recover_producer` or `recover_consumer`.

Cache maintenance is an injected function pair. Clean may round out to a whole line. Invalidate refuses a partial line. The library does not execute cache instructions and does not decide whether memory is physically DMA-reachable.

`irq_mask` is a single-core critical section. It is not multicore synchronisation. `atomic_concurrent` requires lock-free 32-bit atomics. `single_context` is for one execution context and is not ISR-safe.

Shared memory is pointer-free (`magic` `0x4F55524F`, layout version 1, `data_offset` instead of a pointer). `attach` does not reinitialise. A successful Linux `memfd` test is not a universal interprocess guarantee. Reservations contain pointers and stay in the attaching process.

## Storage

1. `spsc_inline<Element, Capacity, Sync, Layout>` keeps storage inside the object.
2. `spsc_view::init` uses caller-owned bytes and a power-of-two capacity chosen at runtime.
3. `compact_layout` puts cursors adjacent. `isolated_layout` gives the producer and the consumer separate 64-byte lines.

Measured on this host with `ouroboros_footprint` (not an MCU timing result):

| Object | Storage | Payload | Overhead |
|---|---:|---:|---:|
| SPSC compact `uint8_t` / 256 | 316 | 256 | 60 |
| SPSC isolated `uint8_t` / 256 | 448 | 256 | 192 |
| SPSC compact `uint32_t` / 1024 | 4156 | 4096 | 60 |
| SPSC isolated `uint32_t` / 1024 | 4288 | 4096 | 192 |
| MPSC compact `uint32_t` / 256 | 2056 | 1024 | 1032 |
| MPSC or SPMC isolated `uint32_t` / 256 | 2176 | 1024 | 1152 |
| History `uint32_t` / 256 | 1048 | 1024 | 24 |

An external `uint32_t` ring of 1024 elements needs 4288 bytes. Compact SPSC control is 60 bytes. Isolated SPSC control is 192 bytes. An MPSC slot is 8 bytes for `uint32_t` in the compact measurement.

## Quick start

```cpp
#include "ouroboros/spsc_queue.hpp"

ouroboros::spsc_inline<int, 1024> ring;
if (ring.push(42) != ouroboros::status::k_ok) {
    return 1;
}
int value = 0;
if (ring.pop(value) != ouroboros::status::k_ok) {
    return 1;
}
```

```bash
cmake --preset host-debug
cmake --build --preset host-debug
ctest --preset host-debug --output-on-failure
```

The routine entry points are `./tools/build.sh` and `./tools/release.sh`. `./tools/release.sh package` writes a local archive. It does not publish. A GitHub release is created only when `OUROBOROS_RELEASE_PUBLISH=1` and the release gate has accepted that exact `main` commit.

Install and consume the package:

```bash
./tools/build.sh consume
```

## Examples

Host programs in `examples/` cover SPSC, MPSC, SPMC, byte streams, bulk and zero-copy transfer, contiguous and wrapping reservations, partial commit, external and runtime storage, DMA ownership with simulated completion, descriptor queues, shared memory, circular history, pre-trigger capture, and backpressure.

`freertos_queue`, `threadx_queue`, and `zephyr_queue` are host stand-ins for a critical section. They do not boot those kernels. A Cortex-M4 push/pop does run under QEMU `netduinoplus2` via `./tools/build.sh emulate`. That smoke test is not a peripheral or DMA qualification.

## Qualification

Host debug and ASan/UBSan have passed the current suite, including two 2.5 s acquisition stalls at 160 KiB/s, capacity-one behaviour, producer and consumer preemption, counter wrap after an idle rebase, shared-memory exchange across two virtual addresses, and external DMA ownership. Details and the commands still outstanding are in `docs/ENGINEERING_JOURNAL.md`.

The live dashboard remains [mrunmoy.github.io/Ouroboros](https://mrunmoy.github.io/Ouroboros/). Desktop timings are not MCU timings.

## Known limits

- MPSC and SPMC do not guarantee lock-free or wait-free progress.
- One SPSC reservation per side.
- Circular history is single-writer. `copy_chronological` is not a concurrent reader.
- Eight-hour endurance has not been run. A Clio endurance process was already using this machine.
- FreeRTOS, ThreadX, and Zephyr have not been booted in this tree.
- Publication is disabled until the owner sets `OUROBOROS_RELEASE_PUBLISH=1`.

## License

MIT. See [LICENSE](LICENSE).
