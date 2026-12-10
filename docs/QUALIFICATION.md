# Qualification

Version under test: 2.0.0. The public headers live in `include/ouroboros/`. The legacy `inc/` rings are gone. These results are host, emulator, and RTOS-port runs. They are not physical-board timings and they are not a DMA-controller test.

## Test-count change

The earlier `./tools/build.sh debug` total of 244 was the C++17 suite. Most of those cases were the same ring behaviour repeated through typed tests (`Point2D`, `Sensor`, `Packet`, `FixedString`, and the other POD fixtures) plus the 25 example binaries.

Removing that surface left 53 debug tests: 28 qualification tests and the same 25 examples. The sanitizer preset builds with examples off, so its 28 tests were the qualification suite alone. The examples were not dropped from the project.

Eleven behaviours that the typed suite had covered, and the first v2 suite did not, are restored in `tests/test_regression.cpp` against the C++20 API:

| Test | Behaviour |
|---|---|
| `SpscCapacityOnePreservesTheOnlySlot` | A one-slot SPSC ring rejects the second push and keeps the first value |
| `ZeroCountReservationIsRejected` | A zero-length reserve is `k_invalid_operation` |
| `ByteStreamKeepsEmbeddedZeros` | Embedded zero bytes are payload, not terminators |
| `StructRoundTripPreservesPaddingBytes` | A trivially copyable struct, including padding, round-trips |
| `BulkWrapMatchesOrder` | A bulk transfer that wraps after an idle rebase stays ordered |
| `WideCacheLineStillTransfers` | `isolated_layout_128` still publishes and consumes |
| `ResetOfIdleRingRestoresCapacity` | `reset` on an idle ring restores the full capacity |
| `SpscConcurrentStreamStaysOrdered` | One producer and one consumer, 20000 values, ordered |
| `MpscProducersDeliverEachValueOnce` | Four producers, each value once |
| `SpmcConsumersSplitTheStreamWithoutDuplication` | Four consumers, 4000 values, no duplicates |
| `ExhaustiveCapacityFourMatchesADeque` | Every 8-operation sequence on a capacity-4 ring matches a `deque` |

Current totals:

| Command | Tests | What it includes |
|---|---|---|
| `./tools/build.sh debug` | 64 | 39 qualification + 25 host examples |
| `./tools/build.sh sanitizers` | 39 | Qualification only. Examples are off in that preset |
| `./tools/build.sh tsan` | 39 | Qualification only, under ThreadSanitizer |

`Regression.ExhaustiveCapacityFourMatchesADeque` is the model check. It walks the capacity-4 ring through push and pop masks and compares the contents with a `std::deque`. There is no separate model checker.

## Host

- Debug, GCC 11.4.0: 64/64.
- ASan + UBSan: 39/39, including both DAQ cases and the forked shared-memory exchange.
- ThreadSanitizer: 39/39. GCC 11's runtime aborts with `unexpected memory mapping` under this kernel's ASLR. `tools/tsan_launcher.sh` runs the binary with `setarch -R`. CMake sets that launcher as `CMAKE_CROSSCOMPILING_EMULATOR` when `OUROBOROS_ENABLE_TSAN` is on, so discovery and ctest both use it. The history test did not report a race.

## DAQ

`tests/test_daq.cpp` pushes 16-byte records at 10240 records/s (160 KiB/s) for 8 seconds with two 2.5 second consumer stalls and a drain between them.

- Capacity 32768 (512 KiB) is lossless when the consumer drains between stalls. One stall peaks near 432 KiB, inside a 512 KiB ring.
- Capacity 4096 (64 KiB) returns `k_full`, keeps order, and checks the sequence checksum.
- `accepted + rejected == attempted` and `consumed == accepted`.

## Platforms

| Target | Result |
|---|---|
| Cortex-M0, M4, M7, R5 objects | Compiled with the Nix Arm GCC 12.3.1. Text sizes 380, 384, 384, 384. M4 instantiation has no heap, exception, or RTTI symbols |
| Cortex-A9 object | Compiled `-mcpu=cortex-a9 -marm`. Text 656. Not executed |
| Cortex-A53 object | Compiled with the Nix AArch64 GCC, `-mcpu=cortex-a53 -ffreestanding`. Not a board boot |
| AArch64 user mode | `qemu-aarch64` ran `build/arm64/smoke` to exit 0. The binary is freestanding (`_start` plus a local `memcpy`) because this machine has no AArch64 glibc sysroot. Not a bare-metal AArch64 board |
| Cortex-M QEMU | `qemu-system-arm -M netduinoplus2` ran the freestanding smoke to exit 0. Not a peripheral or DMA test |

## RTOS ports

These three processes booted a kernel and moved 100 integers through `spsc_inline`. The host examples `freertos_queue`, `threadx_queue`, and `zephyr_queue` are `irq_mask` stand-ins. They are not these runs.

| Port | Command | Result |
|---|---|---|
| FreeRTOS GCC POSIX | `./tools/run_freertos.sh` | Exit 0 at kernel `c47de1b5fa835d94dca33d393ff0cd9a24fa4945`. Sources are fetched into `build/external` and are not part of the archive |
| ThreadX Linux | `./tools/run_threadx.sh` | Exit 0. Objects are compiled into `build/threadx` from the local ThreadX tree. That tree is not modified |
| Zephyr `native_sim/native/64` | `west build -b native_sim/native/64 examples/zephyr_native` then `zephyr.exe` | Printed `ouroboros zephyr ok 100` and `posix_exit(0)`. `ZEPHYR_BASE=/home/mrumoy/ncs/v3.2.4/zephyr` |

Producer and consumer in the Zephyr app share priority 0. `k_yield` only switches to an equal or higher priority, so a lower-priority producer never runs.

## Fuzzing

`./tools/build.sh fuzz` builds `fuzz_spsc`, `fuzz_mpsc`, and `fuzz_spmc` with Clang and libFuzzer and runs each for 15 seconds. A bounded run is not an exhaustive fuzz campaign.

## Performance and external queues

Host throughput and footprint are in `docs/PERFORMANCE.md`. Boost.Lockfree is not installed, so that comparison was not executed. FreeRTOS stream buffers and Zephyr message queues were not timed against the rings: both include a scheduler wait, and a wait-free transfer is a different workload. Timing them together would report the scheduler, not the buffer. The RTOS runs above are correctness runs.

## Eight-hour runs

The continuous campaigns and the meaning of `delivered` and `rejected` are in [ENDURANCE.md](ENDURANCE.md). The Raspberry Pi wall clock was behind the build host. That discrepancy is recorded there and was not edited out of the saved log. The run length is the monotonic `elapsed_ms` of 28800000.

## Publication

`./tools/release.sh package` writes `dist/ouroboros-v2.0.0.tar.gz`. The archive is the headers, the CMake package, the license, and the README. It does not contain the tests or GoogleTest. SHA-256:

`d2e3fa3de57c0417a89a4a3354048e9df741514a43a37b1ea1db3d86c06c02fc`

`examples/consume_package` against that install printed `consume_package ok 131072`.

`.github/workflows/release.yml` calls `gh release create` only when the repository variable `OUROBOROS_RELEASE_PUBLISH` is `1`. That variable is not set. Nothing in this qualification pushes, tags, or publishes.
