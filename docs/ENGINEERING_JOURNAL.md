# Engineering journal

Resume file for the Ouroboros production-readiness mission. Update this file at the end of every work session before stopping. A new agent should read this file before editing the tree.

Last updated: 2026-12-10, after the host-debug run. Branch `main`. HEAD is still the published commit `4fed4da8cacadd37b8ab2eb37b88fe761ca4a2dd` ("Add Windows and macOS CI jobs (#8)"). All mission work is uncommitted. Do not push, tag, or publish. Do not rewrite history. Do not modify `~/sandbox/cpp/network-stack` or `~/sandbox/cpp/hephaestus`.

## How to resume

1. Read this journal, then `docs/CODING_STANDARD.md` once it exists.
2. Do not restart completed items. The legacy capacity-1 defect is already reproduced and fixed. The DAQ partial-read hang is already fixed.
3. Host debug is green: `./tools/build.sh debug` passed 244 tests in `build/host-debug` (legacy suite, qualification, DAQ, shared memory, and all 25 examples). Do not repeat that run unless sources change.
4. Formatting has been applied with `./tools/build.sh format-fix`. `./tools/release.sh check` passed and prints `v1.1.0`. Publication remains disabled.
5. Do not start the eight-hour endurance until sanitizers and clang are clean and that revision is committed locally. A 30-second soak is smoke only.

## Constraints that later edits must keep

- Header-only bounded-memory library. No allocator, scheduler, IPC framework, DMA driver, or persistent store. No MPMC, variable-length records, priority queues, or core blocking waits.
- No mandatory dependency on Elysium, Hephaestus, Mnemosyne, Aether, Vortex, Chronos, Clio, Charon, Iris, Atlas, or an RTOS.
- Core path: no heap, exceptions, or RTTI. New API is C++20. Legacy `inc/` stays source-compatible and C++17. Do not include `include/ouroboros/` from `inc/`.
- Legacy `ControlBlock` layout is unchanged: cache-line-aligned head, pad, tail, pad, then slots. New zero-copy state lives only in the new types.
- Legacy method names stay camelCase (`push`, `pop`, `readAvailable`, `writeAvailable`, `rebaseIfEmpty`). New API is snake_case.
- Proposed release is **v1.1.0**, not v0.1.0. The only tag is `v1.0.0` at `df296508079fc47de9775cf9f027ac03c9cdbae9`. It is not an ancestor of `main`. Merge-base with HEAD is `02e2fbd` ("Harden static assertions"). Do not move that tag.
- Publication stays disabled unless `OUROBOROS_RELEASE_PUBLISH=1` after explicit owner approval. That variable is not set.
- SPSC copy path is wait-free for one producer and one consumer. MPSC and SPMC are not lock-free and not wait-free: a producer preempted between claim and publish blocks the FIFO prefix. Say that in docs.
- One outstanding SPSC write reservation and one outstanding read reservation. External DMA ownership must not be rewound by `cancel()`.
- Circular history is not a FIFO. `copy_chronological` is same-context or quiesced, not a concurrent reader.
- Host FreeRTOS, ThreadX, and Zephyr examples are simulations. Do not claim on-target execution. `arm-none-eabi-g++`, `aarch64-linux-gnu-g++`, and `qemu-system-arm` are absent on this machine.
- CI stays on GitHub-hosted runners. There is no self-hosted runner. Fork pull requests must not be sent to private infrastructure.
- Commit style is `feat(scope):` / `fix(scope):` / `docs:` / `test:` / `build:` / `ci:`. No agent signatures or co-author trailers. Copyright on new files: `SPDX-License-Identifier: MIT` and `Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>`. Do not replace the existing LICENSE attribution.

## Verified before this journal

These results are from the previous session, against the old `./build` tree, before the root `CMakeLists.txt` rewrite:

- Legacy `./build/test/ringbuffer_tests`: 195 tests passed. Capacity-1 regression is `test/CapacityOneDefectTest.cpp`. The second push must `ASSERT_FALSE` so a regression fails instead of hanging in SPMC `pop`.
- `./build/tests/ouroboros_qualification` filtered run passed 7 tests: contiguous exhaustion, both DAQ cases (~3.1 s each), irq mask, single context, cache maintenance, and shared-memory mappings plus fork.
- DAQ: 16-byte records, 10240 records/s (160 KiB/s). Capacity 32768 is lossless across a 2.5 s stall. Capacity 4096 reports full, preserves order and checksums, and recovers. The producer is not slowed to hide loss.
- Defect that was real: MPSC/SPMC capacity 1 published `pos+1`, which aliases the recycle value when capacity is 1. Fixed with explicit sequence states empty=0, writing=1, ready=2, reading=3. General capacity uses unsigned modular distance, not a signed 32-bit difference.
- Defect that was real: `reserve_read_contiguous_partial(32)` returned `k_empty` when fewer than 32 records remained, and the DAQ consumer looped forever. Partial reservations now shrink to `min(requested, total available, contiguous)`.

## Written and not yet built

`CMakeLists.txt` is now project version 1.1.0, interface target `ouroboros::ouroboros`, C++17 for the interface, install/export, and sanitizer options. Presets in `CMakePresets.json` use Ninja and `build/host-*`. Ninja is installed (`/usr/bin/ninja`). clang-format is `/home/mrumoy/.local/bin/clang-format`.

`tools/build.sh` and `tools/release.sh` are executable. `tools/check_no_alloc.py` and `tools/release_gate.py` exist. `tools/instantiate.cpp` is compiled as an object library by the qualification preset, which debug enables, so it compiled. `check_no_alloc.py` has not been run on that object yet.

`examples/` has 25 host programs, all executed by ctest, plus `examples/consume_package/`, which has not been installed and built. `qualification/endurance.cpp` and `qualification/footprint.cpp` compiled as part of the debug preset and have not been run. `tests/CMakeLists.txt` compiles `test_shared.cpp` only on UNIX and uses MSVC warning flags on MSVC. Windows and macOS were not executed here.

`docs/CODING_STANDARD.md`, `AGENTS.md`, and `.clang-format` exist. `.clang-tidy` is not written. `.github/workflows/ci.yml` is named `CI` and its Ubuntu jobs call `./tools/build.sh`. macOS and Windows jobs still call CMake directly and were not run. `.github/workflows/release.yml` packages an eligible commit and refuses to create a GitHub release. README and `assets/banner.png` are not done. Banner source is `/home/mrumoy/Downloads/Emerald Ouroboros Temple Banner-2.png`. The old `./build` directory is stale. Use `build/host-debug`.

The old `./build` directory is stale relative to the rewritten root `CMakeLists.txt`. Prefer the presets. Do not treat `./build` test results as covering the new CMake.

## Decisions

- New canonical headers live in `include/ouroboros/`. Legacy headers stay in `inc/`.
- `status` values: `k_ok`, `k_full`, `k_empty`, `k_insufficient_contiguous`, `k_invalid_reservation`, `k_invalid_operation`, `k_contention`, `k_device_owned`, `k_invalid_configuration`.
- Sync policies: `single_context`, `atomic_concurrent`, `irq_mask<Enter, Leave>`. IRQ masking is single-core only. `k_max_retries` for the atomic policy is 1024. Legacy MPSC/SPMC gained a fourth template parameter `MaxRetries=1024`.
- Layouts: `compact_layout` is 4-byte alignment without isolation. `isolated_layout` pads producer and consumer cursors onto separate 64-byte lines. `isolated_layout_128` exists for 128-byte lines.
- Shared-memory magic is `0x4F55524F`, layout version 1. `attach` does not placement-new or reset. Reservations contain pointers and are process-local. The shared region is pointer-free.
- `spsc_inline` stores `data_offset` as a byte distance. `spsc_view` is the external and runtime-capacity handle. Capacity must be a non-zero power of two.
- Cache operations are function pointers supplied by the caller. Clean may round out to whole lines. Invalidate refuses a partial line. The library emits no cache instructions.
- MPSC/SPMC progress hooks (`contention_hook`) exist so tests can pause between claim and publish. The default hook is inlined away.
- Endurance binary keeps one ring for the whole process. Modes: `spsc` (optional `--overload`), `mpsc`, `spmc`, `history`. Default smoke is 30 s via `OUROBOROS_SOAK_SECONDS`. Eight-hour evidence is `28800`. Logs belong in `qualification/evidence/<stamp>/` and should be kept.
- Host-release preset does not enable Google Benchmark. `./tools/build.sh benchmark` turns benchmarks on. Preserve `pages.yml` and the coverage and dashboard badges.

## Next actions, in order

1. Run `./tools/build.sh sanitizers`, then `./tools/build.sh clang`. The shared-memory test forks; if ASan or TSan rejects that, skip only that test under the sanitizer and record the reason. Do not silence a real race.
2. Run `./tools/build.sh consume`, `./tools/build.sh benchmark` for the footprint numbers, and `python3 tools/check_no_alloc.py` on `build/host-debug/qualification/CMakeFiles/ouroboros_instantiate.dir/__/tools/instantiate.cpp.o` or the equivalent object.
3. README with `assets/banner.png` at the top, existing coverage and dashboard badges, and no claim of MCU timing or physical DMA qualification. Preserve `pages.yml`.
4. Local commits on `main` once sanitizers are green. Then build `ouroboros_endurance` from that revision and launch four parallel eight-hour processes. Docs-only commits after that do not invalidate the recorded binary hash.
5. Finish the qualification report, capability matrix, performance and footprint reports, package inventory, and proposed publication log from measured results.

## Session log

- 2026-12-10: Journal created. Implementation from the prior session was present and uncommitted.
- 2026-12-10: Added the coding standard, agent instructions, clang-format, release scripts, and the release workflow. Formatted the tree. `./tools/build.sh debug` passed 244 tests, including both DAQ cases and every host example. Sanitizers, clang, package consume, footprint, README, banner, commits, and endurance have not been run.
- 2026-12-10: An older shell, "Build and run capacity-one regression tests", was aborted. It ran before the capacity-1 fix: MPSC `push(2)` returned true and lost the value, then SPMC `pop` hung. That process is dead. The later debug run already passed `MpscQueue.CapacityOneDoesNotOverwrite` and `SpmcQueue.CapacityOneDoesNotOverwriteOrSpin`. Do not rerun that stale `./build` command.
- 2026-12-10: `./build/tests/ouroboros_qualification` (pid 2029122) was still spinning in `DaqAcceptance.SufficientCapacityIsLossless` from before the partial-read fix. It was killed. The wrapper shell then printed `Terminated` and `RUN:143`, and its own exit code was 0 only because `echo` was the last command. That is not a pass. The passing run is `build/host-debug`. A separate Clio endurance process was already running and was left alone.
