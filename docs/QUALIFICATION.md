# Qualification

Version under test: 2.0.0. The public headers live in `include/ouroboros/`. The legacy `inc/` rings are gone. Host, emulator, and RTOS-port runs are below. The STM32H743 section is the physical qualification. Host numbers are not Cortex-M cycle counts.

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

## STM32H743, CMSIS-DAP serial 1029

The board is an STM32H743 at 400 MHz. The measured D-cache line is 32 bytes. The chip id printed by the bare-metal image is `537093200`. Production headers were not changed for this run: `include/` at `85745052e59507e981c2494f00286a1a6c533d49` is the qualified library. Firmware lives in `hw/stm32h743/`. It is not part of the installed package. The probe was relinquished after the campaign. These results are not a reason to open it again.

The library does not program DMA and does not emit cache instructions. The firmware does. SPSC remains one producer and one consumer. SPMC on this single core is work distribution, not broadcast. `irq_mask` is a single-core critical section.

Bare-metal log `qualification/evidence/h743/bare-metal-qual.log`, elf SHA-256 `30f49865870edc3e058762ceb898eb3d8464e5f283732743216b23a5e7466ede`, `SUMMARY pass=10 fail=0`.

| Case | Result |
|---|---|
| Second SPSC producer | SKIP, one producer and one consumer only |
| SPMC broadcast | SKIP, work distribution, not broadcast |
| `irq_mask` as multicore synchronisation | SKIP, single-core mask only |
| SPSC copy order, saturation, cancel and external ownership | PASS |
| DMA into a line-aligned reservation, cache clean and invalidate, USART DMA | PASS |
| SPSC index laps, history pin, IRQ mask, TIM6 producer | PASS |
| Nested MPSC producers, SPMC preemption | PASS |

One cycle at 400 MHz is 2.5 ns. The sample loop and the 50 ms window are both reported. The window also checks checksums and reads the cycle counter.

| Measurement | min | p50 | p99 | max |
|---|---:|---:|---:|---:|
| SPSC copy push and pop, cycles | 186 | 186 | 186 | 257 |
| SPSC zero-copy reserve, commit, reserve, release, cycles | 111 | 112 | 112 | 344 |
| Volatile baseline store, cycles | 10 | 10 | 10 | 12 |
| Clean one 32-byte line, including barriers, cycles | 59 | 59 | 59 | 63 |
| Invalidate one 32-byte line, including barriers, cycles | 59 | 59 | 59 | 63 |

A 50 ms window moved 104712 copy pairs and 57142 zero-copy pairs. The baseline loop completed 799999 iterations in that window. DMA1 moved 32 bytes, including driver setup, in 465 cycles. The TIM6 body, excluding exception entry, used 6130 cycles across 51 interrupts and peaked at 180. Text 12300, data 4, bss 10424, SPSC storage 352, stack used 1472 of 8192.

| Kernel | Log | Elf SHA-256 | Result |
|---|---|---|---|
| FreeRTOS V10.6.2, static allocation | `freertos-qual.log` | `05c352d7ca301f0504f066309418760819dde745986a83aa016e5cb7a4ef9221` | pass=6 fail=0 |
| ThreadX cortex-m7 | `threadx-qual.log` | `99cb2f17e4968819839fc43f062da8a189eb9cc4ce2a42da3e8857b07c497b83` | pass=6 fail=0 |
| Zephyr 4.2.99, nRF Connect SDK v3.2.4 | `zephyr-qual.log` | `df73fcf2684baf25a7441787bce6a4db102ca4dce1592d5a6508c88c24ab3b36` | pass=6 fail=0 |

Each kernel ran saturation, history, SPSC, MPSC, SPMC work distribution, and a DMA publish. The Zephyr log includes the Zephyr boot banner. The host FreeRTOS, ThreadX, and Zephyr examples earlier in this file are stand-ins. They are not these images.

## Eight-hour runs

The continuous campaigns and the meaning of `delivered` and `rejected` are in [ENDURANCE.md](ENDURANCE.md). The Raspberry Pi wall clock was behind the build host. That discrepancy is recorded there and was not edited out of the saved log. The run length is the monotonic `elapsed_ms` of 28800000.

## Publication

`./tools/release.sh package` writes `dist/ouroboros-v2.0.0.tar.gz` for that tag. The archive is the headers, the CMake package, the license, and the README. It does not contain tests, evidence, firmware, or GoogleTest. An earlier local archive hashed to `d2e3fa3de57c0417a89a4a3354048e9df741514a43a37b1ea1db3d86c06c02fc` before later README edits. The published v2.0.0 asset checksum is the one attached to the GitHub release, checked by downloading that asset. That version file rejects a 32-bit `find_package`. v2.0.1 keeps the same headers apart from the patch number and marks the package architecture independent. `./tools/build.sh package-arch` is the regression.

`examples/consume_package` against an install of this package prints `consume_package ok 131072`.

`.github/workflows/release.yml` creates a GitHub release only when `OUROBOROS_RELEASE_PUBLISH` is `1` and the gate accepts the commit. A direct push does not satisfy the merged-pull-request path. `v1.0.0` stays at `df296508079fc47de9775cf9f027ac03c9cdbae9`.
