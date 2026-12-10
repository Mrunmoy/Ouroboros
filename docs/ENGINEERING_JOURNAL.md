# Engineering journal

Read this before editing. Update it before stopping. Do not push, tag, or publish. Do not modify Aether or any other repository.

Last updated: 2026-12-10. The v2.0.0 feature freeze remains `502123f`. The public API does not grow unless a freeze-blocking defect shows up. Do not push, tag, or publish.

## Current commits

Published history and the tag `v1.0.0` (`df296508079fc47de9775cf9f027ac03c9cdbae9`) are unchanged. Local `main` is ahead of `origin/main` and has not been pushed.

| Commit | Subject |
|---|---|
| `4fed4da` | Add Windows and macOS CI jobs (#8) — last published commit |
| `f657ffa` | fix(ring): stop capacity-one overwrite and bound CAS retries |
| `23fcd50` | feat(api): add C++20 zero-copy queues and circular history |
| `7ab380a` | build: add canonical scripts, examples, and host qualification |
| `23e5154` | feat(api)!: replace the legacy rings with the C++20 v2 surface |
| `667429e` | build: run a QEMU Cortex-M smoke and document v2 |
| `ebadbaf` | docs: record the v2 checkpoint and the remaining commands |
| this commit | feature freeze: regression coverage, RTOS ports, and the contracts |

Proposed release is **v2.0.0**. The v1 camelCase headers in `inc/` are gone. Do not restore them. Do not move `v1.0.0`.

`docs/CONTRACTS.md` is the buffering, reservation, and ownership contract for Aether. `docs/QUALIFICATION.md` is the evidence index. `docs/PERFORMANCE.md` holds the host numbers, including the result that zero-copy is slower than copy for an 8-byte element.

## What passed

- `./tools/build.sh debug` — 64/64. That is 39 qualification tests plus 25 host examples. The 11 new cases are in `tests/test_regression.cpp`.
- `./tools/build.sh sanitizers` — ASan+UBSan, 39/39. Examples are off in that preset. The earlier 28 was the pre-regression qualification suite, not a silent loss of the examples.
- `./tools/build.sh tsan` — 39/39. GCC 11 TSan aborts on this kernel's ASLR unless the process is started with `setarch -R`. `tools/tsan_launcher.sh` is `CMAKE_CROSSCOMPILING_EMULATOR` when TSan is on. No history race was reported.
- `./tools/build.sh clang` — Clang 14, 64/64. This machine's Clang does not see GCC 11's C++ headers or `libstdc++` unless `tools/build.sh` adds them. The script does that when `/usr/include/c++/<gcc major>/atomic` exists.
- `./tools/build.sh fuzz` — `fuzz_spsc`, `fuzz_mpsc`, and `fuzz_spmc`, about 15 seconds each, exit 0. Not an exhaustive campaign.
- `./tools/build.sh arm` — M0 text 380, M4/M7/R5 text 384, A9 text 656. A53 freestanding object compiled. `check_no_alloc.py` passed on the M4 object.
- `./tools/build.sh arm64` — `qemu-aarch64` ran the freestanding smoke to exit 0. No AArch64 glibc sysroot is installed, so the binary supplies `_start` and `memcpy`. Not a bare-metal board.
- `./tools/build.sh emulate` — QEMU `netduinoplus2` smoke, exit 0. Not DMA.
- `./tools/run_freertos.sh` — POSIX port, kernel `c47de1b5fa835d94dca33d393ff0cd9a24fa4945`, 100 ordered integers, exit 0. The kernel is fetched into `build/external` and is not committed.
- `./tools/run_threadx.sh` — Linux port compiled into `build/threadx` from `/home/mrumoy/sandbox/embedded/rtos/threadx`. Exit 0. That tree was not modified.
- `examples/zephyr_native` — `ZEPHYR_BASE=/home/mrumoy/ncs/v3.2.4/zephyr`, board `native_sim/native/64`. Printed `ouroboros zephyr ok 100` and `posix_exit(0)`. The producer shares priority 0 with main because `k_yield` does not run a lower-priority thread.
- `./tools/build.sh benchmark` — numbers are in `docs/PERFORMANCE.md`. Boost.Lockfree is absent. FreeRTOS stream buffers and Zephyr queues were not timed; they are scheduler waits, not the same workload.
- `./tools/build.sh format` passes. `inc/` is no longer on the format search path.

The host examples `freertos_queue`, `threadx_queue`, and `zephyr_queue` remain irq-mask stand-ins. The three commands above are the runtime tests.

## Test-count accounting

244 was the C++17 typed suite plus examples. After the legacy headers were removed, debug was 53 (28 qualification + 25 examples) and the sanitizer preset was 28 because it does not build examples. The unique behaviours that drop removed are back in `tests/test_regression.cpp`. Debug is now 64. Sanitizer and TSan are 39. Detail is in `docs/QUALIFICATION.md`.

## Endurance

Do not start the four eight-hour campaigns by hand, and do not run them while Clio, Atlas, or Aeolus is busy. After this commit the tree must be clean. Then:

```bash
nohup ./tools/endurance_when_idle.sh > qualification/evidence/launcher.log 2>&1 &
```

The script writes `qualification/evidence/launcher.pid`, waits until those workloads are gone and the one-minute load is under half the CPU count, refuses a dirty tree, builds `build/endurance-freeze/qualification/ouroboros_endurance` in Release, and runs spsc (`--overload`), mpsc, spmc, and history for 28800 seconds at `nice -n 19`. Evidence lands in `qualification/evidence/<utc>/` with the revision, the binary sha256, and the four logs. `qualification/evidence/` and `dist/` are gitignored. A 30 second soak is not this campaign.

Expected `k_full` and `k_contention` rejects are not successful deliveries. `unexpected` must stay 0.

The desktop launcher pid 3133352 was stopped on 2026-12-10 after the four campaigns were placed on other machines. `qualification/evidence/campaigns-distributed` records the assignment. `tools/endurance_when_idle.sh` now exits if that file exists. Do not start another desktop launcher. Clio, the Atlas fuse test, and the Aeolus endurance processes were left running.

## Pi 3B+ native campaign

SSH host `pi3b` (`pi3b-plus-01.local`) is the Raspberry Pi 3 Model B Plus Rev 1.4. Do not SSH to `pi2b`. That board is the Atlas Pi 2B.

Checked 2026-12-10: model string matches, load 0.00, no mnemosyne, soak, cmake, or endurance process. The graphical session is the normal desktop, not a qualification job. The Pi wall clock read `2026-11-21T23:31:12Z` while the build host read `2026-12-10T03:55:43Z`. The clock was not changed. Campaign length uses `steady_clock`.

Frozen tree `502123f299241ea32796c9b37fb01fbc5e1731d0` is at `~/ouroboros-freeze/502123f299241ea32796c9b37fb01fbc5e1731d0` on the Pi. `qualification/endurance.cpp` SHA-256 matches the host: `8428b0eec6b2a34c03cdd9314bd77ccd83b426a6b79550a7e12aa0a6c6fff3f4`. Native binary SHA-256 `09a6c85d5543b1cccf9d743f65be6689e770db6293f86251f7b662f2bb8d56f7`, ELF AArch64, g++ 14.2.0 `-O2 -mcpu=native`. A 3 second smoke delivered 14913242 records with `unexpected=0`.

The eight-hour SPSC run with `--overload` finished. Exit 0. `elapsed_ms=28800000`. Delivered 69476281866, rejected 69015954161, unexpected 0, integrity 0, ordering 0. The Pi wall clock at the end read `2026-11-22T07:31:12Z`; the duration is from `steady_clock`. Evidence is in `qualification/evidence/pi3b-502123f/`. The in-process `rss_kb` field stayed 0; the sidecar log has RSS.

## hpserver1

SSH host `hpserver1` (`hpserver1.localdomain`, user `litu`) answered. Ubuntu 6.8.0, x86_64, 2 CPUs, 5.8 GiB RAM with about 4.6 GiB available, load 0.00. No Ouroboros, Atlas, Clio, Aeolus, or Aether process. Idle GitHub runner listeners and `monitor_blackeye.py` on `/dev/ttyUSB0` were left running. Nothing in SSH configuration or system settings was changed.

The same revision `502123f` was built natively with g++ 13.3.0 `-O2 -march=native`. Source SHA-256 matches the Pi and the host. Binary SHA-256 `56f5bd0f8c61ac1dc18f173250d7638cea2f7b26779b0606be3172847f0e34b8`, ELF x86-64. Two-second smokes: MPSC delivered 23595471 rejected 812858; SPMC delivered 25231565 rejected 21684; history delivered 28825032. All three had `unexpected=0`.

The tree was first created on the Samsung SSD (`/dev/sdb1`, mounted at `/home`). That was the wrong disk. hpserver1 has three drives: SanDisk SSD PLUS (`sda`, the OS root), Samsung SSD 850 (`sdb`, `/home`), and Kingston SA400 (`sdc`, `/mnt/ssd1`). After the processes had exited, the tree was moved to `/mnt/ssd1/litu/ouroboros-freeze`. `/home/litu/ouroboros-freeze` is now a symlink to that path. The binary checksum is unchanged. fstab and other mounts were not edited.

All three finished at `2026-12-10T11:58:25Z` with exit 0 and `unexpected=0`. MPSC delivered 24125417724 and rejected 96497970. SPMC delivered 22024951123 and rejected 23171714. History delivered 387644618508 with 90 sample-counter wraps. Copies are in `qualification/evidence/hpserver1-502123f/`.

## Toolchains off PATH

- ARM GCC 12.3.1: `/nix/store/dz5r86ziyyqxasvqsf7fzd6ah0qmj095-gcc-arm-embedded-12.3.rel1/bin/arm-none-eabi-g++`
- ARM GCC 15.3: `/nix/store/8im8fi1g72flhxjqarv43ykdcdjcl5sw-gcc-arm-embedded-15.3.rel1/bin/arm-none-eabi-g++`
- QEMU 8.2.7: `/nix/store/b3y5973cmdf67x82053m46ly2g04d69r-qemu-8.2.7/bin/qemu-system-arm` and `qemu-aarch64`
- AArch64 g++: `/nix/store/9i3g254ixs9pbcr3c2n5ld3rdbjrvjii-aarch64-unknown-linux-gnu-gcc-wrapper-13.3.0/bin/aarch64-unknown-linux-gnu-g++`
- `west`: `/home/mrumoy/.local/bin/west`
- Zephyr: `/home/mrumoy/ncs/v3.2.4/zephyr`
- ThreadX: `/home/mrumoy/sandbox/embedded/rtos/threadx`
- FreeRTOS POSIX kernel, pinned, under `build/external/FreeRTOS-Kernel` after `./tools/run_freertos.sh`

A missing required tool exits 1 and writes `build/limitations/`. Do not turn that back into a successful skip.

## Contracts that must stay

- No heap, exceptions, or RTTI on the core path. No MPMC, variable-length records, priority queues, or blocking waits.
- SPSC: one write reservation and one read reservation. External ownership is not rewound by `cancel`.
- MPSC and SPMC are not lock-free and not wait-free.
- `irq_mask` is not multicore synchronisation.
- Shared memory has no pointers. `attach` does not reset.
- Publication stays off unless `OUROBOROS_RELEASE_PUBLISH=1`. The release workflow calls `gh release create` only in that case. Do not set it here.

## Publication

The owner authorised v2.0.0. Production headers match `502123f299241ea32796c9b37fb01fbc5e1731d0` (`git diff 502123f HEAD -- include` is empty). `docs/ENDURANCE.md` records the monotonic eight-hour results, the Pi wall-clock discrepancy, and the difference between FIFO deliveries, history writes, and backpressure rejections. The saved logs were not edited. `v1.0.0` stays at `df296508079fc47de9775cf9f027ac03c9cdbae9`.

`./tools/release.sh trigger` publishes only when `OUROBOROS_RELEASE_PUBLISH=1` and the gate sees a successful CI push of that exact commit on main. It does not move an existing tag.

## Next command

Do not start the endurance campaigns again. Do not SSH to `pi2b`. The remote trees have been removed.
