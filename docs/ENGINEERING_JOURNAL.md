# Engineering journal

Read this before editing. Update it before stopping. Do not push, tag, or publish. Do not modify Aether or any other repository.

Last updated: 2026-12-13. The queue, history, sync, cache, status, and layout headers are unchanged from v2.0.0. `version.hpp` is 2.0.1. v2.0.1 is `81c6dd10a06597a31e3edcbabf0115f271596c86`. v2.0.0 is `a5898f9649e13f479b29794aad7531c5f0e270c9`. v1.0.0 remains `df296508079fc47de9775cf9f027ac03c9cdbae9`. The STM32H743 probe was relinquished. Do not retag v2.0.0 or v2.0.1 and do not open probe 1029.

## Current commits

`v1.0.0` remains `df296508079fc47de9775cf9f027ac03c9cdbae9`. The owner approved one history rewrite. The rewritten history ends at `85745052e59507e981c2494f00286a1a6c533d49`. Ordinary commits after that published v2.0.0. The parent of the first rewritten commit is still the published `4fed4da8cacadd37b8ab2eb37b88fe761ca4a2dd`. Author and committer are `mrunmoy <mrumoy@gmail.com>`. The endurance tree is `432380de7405e09a14fc53bc72f4f7664902a3a7`, the same tree as the old `502123f299241ea32796c9b37fb01fbc5e1731d0`. The saved host logs still name `502123f` and were not edited. Do not force-push again.

The short names below are the rewritten commits. Do not check out the pre-rewrite names.

| Commit | Subject |
|---|---|
| `4fed4da` | Add Windows and macOS CI jobs (#8) — unchanged parent |
| `1bf3f4c` | fix(ring): stop capacity-one overwrite and bound CAS retries |
| `50b6199` | feat(api): add C++20 zero-copy queues and circular history |
| `d13b505` | build: add canonical scripts, examples, and host qualification |
| `c6ff513` | feat(api)!: replace the legacy rings with the C++20 v2 surface |
| `4c4628d` | build: run a QEMU Cortex-M smoke and document v2 |
| `75ba889` | docs: record the v2 checkpoint and the remaining commands |
| `bce0a49` | test: qualify the v2.0.0 feature freeze |
| `432380d` | build: make the local release archive reproducible |
| `8574505` | docs: record endurance results and gate the v2.0.0 release |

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

SSH host `pi3b` (`pi3b-plus-01.local`) is the Raspberry Pi 3 Model B Plus Rev 1.4. `pi2b` is the Atlas Pi 2B. On 2026-12-13 a packaging check used `/tmp` there and changed no system package, clock, SSH setting, or Atlas file. Do not SSH there again without authorisation.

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

## STM32H743, probe 1029 only

The board is an STM32H743 at 400 MHz. D-cache line measured 32 bytes. No production header changed. Unsupported combinations were printed `SKIP` and were not run: a second SPSC producer, SPMC broadcast, and `irq_mask` as multicore synchronisation.

Bare metal, log `qualification/evidence/h743/bare-metal-qual.log`, elf `30f49865870edc3e058762ceb898eb3d8464e5f283732743216b23a5e7466ede`, `SUMMARY pass=10 fail=0`. At 400 MHz one cycle is 2.5 ns. Sampled SPSC copy push+pop was min/p50/p99 186 cycles (465 ns) and max 257 (642.5 ns). Sampled zero-copy reserve/commit/reserve/release was min 111 (277.5 ns), p50/p99 112 (280 ns), max 344 (860 ns). A 50 ms window delivered 104712 copy pairs and 57142 zero-copy pairs. The zero-copy window includes checksum and cycle-counter reads, so it is not the same number as the sample. A volatile baseline store was 10 cycles typical, max 12. Cleaning or invalidating one 32-byte line, including the barriers, was 59 cycles typical, max 63. DMA1 memory-to-memory of 32 bytes, including driver setup, was 465 cycles. The TIM6 body, excluding exception entry, averaged about 120 cycles and peaked at 180 over 51 interrupts in 100 ms. Text 12300, data 4, bss 10424, SPSC storage 352, stack used 1472 of 8192.

FreeRTOS V10.6.2, static allocation only, elf `05c352d7ca301f0504f066309418760819dde745986a83aa016e5cb7a4ef9221`, `SUMMARY pass=6 fail=0`. ThreadX cortex-m7, elf `99cb2f17e4968819839fc43f062da8a189eb9cc4ce2a42da3e8857b07c497b83`, `SUMMARY pass=6 fail=0`. Zephyr 4.2.99 from nRF Connect SDK v3.2.4, elf `df73fcf2684baf25a7441787bce6a4db102ca4dce1592d5a6508c88c24ab3b36`, boot banner present, `SUMMARY pass=6 fail=0`. Each kernel ran saturation, history, SPSC, MPSC, SPMC work distribution, and a DMA publish into an SPSC reservation. The nRF Connect SDK tree, the ThreadX tree, and the Cube tree were not modified.

## Physical endurance

Finished on probe 1029. Started `2026-12-12T01:38:25Z`. Library commit `85745052e59507e981c2494f00286a1a6c533d49`. Firmware `build/h743/endurance.elf`, SHA-256 `e8cfa172bbd09cb89755476645ce8315870ec679557480067d5fbbc58555d6f3`. UART log `qualification/evidence/h743/endurance-uart.log` (481 lines). The image is bare metal: one TIM6 consumer, one foreground producer, DMA publish with external ownership, a drained cancel window, and saturation rejects. `nm` showed no malloc or operator new. The uint32 sequence rolled once between `s=21480` and `s=21540`. The closing line is:

```
FINAL s=28800 accepted=5753194799 rejected=146069365293 cancelled=1403903 delivered=5753194799 unexpected=0 sentinel=0 dma=1403903 rollover=1 fault=0
```

Accepted and delivered are equal after the final drain. Rejected counts are `k_full` backpressure. Cancelled counts are reservations that were not published. Each service window cancelled one reservation and published one DMA pair, so `cancelled` equals `dma`. An earlier image, `a74fef173c7dd5a32a0686642ac99c6b2bfbef48c9bce515a101ab697f26ba78`, stayed saturated and recorded `cancelled=0`. It was replaced before the eight hours. Its one minute is `endurance-uart-starved.log` and is not the campaign.

## Publication

v2.0.0 is https://github.com/Mrunmoy/Ouroboros/releases/tag/v2.0.0 at `a5898f9649e13f479b29794aad7531c5f0e270c9`. CI run https://github.com/Mrunmoy/Ouroboros/actions/runs/48964969119 was a successful push of that SHA on main. The downloaded archive SHA-256 is `df0c81b78cd745be392dbafff29031ad9bddd8b1c11be8a4f3290d6c7b304073`. Its headers match `85745052e59507e981c2494f00286a1a6c533d49`. `v1.0.0` was not moved.

`OUROBOROS_RELEASE_PUBLISH` is `1`. A direct push still gets `should_release=false` because it is not a merged pull request. The release workflow for this SHA recorded that decision in https://github.com/Mrunmoy/Ouroboros/actions/runs/48965144106. A later release needs a version bump. The gate does not move an existing tag.

## Package pointer size

Published v2.0.0, archive SHA-256 `df0c81b78cd745be392dbafff29031ad9bddd8b1c11be8a4f3290d6c7b304073`, writes a version file that records an 8-byte pointer. `find_package(ouroboros 2.0.0)` then reports `version: 2.0.0 (64bit)` and sets the package unsuitable. That happened with `arm-none-eabi-g++` on the build host and again with the Pi 2B's native `g++` 14.2.0 (`armv7l`, ELF 32-bit). The headers themselves were not the problem. Aether's workaround was to copy them.

v2.0.1 keeps `COMPATIBILITY SameMajorVersion` and adds `ARCH_INDEPENDENT`. A request for 2.0.0 or for 2.0.1 exactly is accepted. A request for 2.1.0 or 3.0.0 is rejected. `tools/package_arch.sh` installs the tree and runs both checks, then builds the consumer. The 64-bit consumer printed `package_consumer ok 131073`. The 32-bit configure uses `arm-linux-gnueabihf-g++` when it is present and `arm-none-eabi-g++` otherwise. CI installs the former before `./tools/build.sh validate`.

On the Pi 2B the fixed prefix was consumed from `/tmp` with a CMake 3.31.6 tree that was extracted there and not installed. The native binary is ELF 32-bit ARM and printed `package_consumer ok 131073`. The board clock was left behind. The temporary files were removed.

`git diff v2.0.0 -- include` is only `version.hpp`: the comment and `k_patch` changed from 0 to 1. `k_packed` is `0x020001`. No other production header changed. The H743 logs and elf hashes were not edited.

`./tools/build.sh all`, then `fuzz`, then `consume`, finished on 2026-12-13. Debug, release, and Clang were 64/64. Sanitizers and TSan were 39/39. Examples were 25/25. Format passed. Cortex-M objects, the AArch64 smoke, and the QEMU smoke passed. The bounded fuzz run completed. `consume_package` and `package_consumer` both printed `131073`.

The release job leaves an existing tag where it is. v2.0.1 is published by the merged pull request, not by a direct push. The archive configure does not build the test suite when `test/vendor/googletest` is absent. The release checkout does not fetch that submodule.

v2.0.1 is https://github.com/Mrunmoy/Ouroboros/releases/tag/v2.0.1 at `81c6dd10a06597a31e3edcbabf0115f271596c86`. The main-push CI is https://github.com/Mrunmoy/Ouroboros/actions/runs/49035785413. The release workflow is https://github.com/Mrunmoy/Ouroboros/actions/runs/49035965920. The downloaded archive SHA-256 is `b68c270d9c83df927203d94c8987d0ea23d922df2f796b4e87ca335f27d6866a`. It contains headers, the CMake package, the license, and the README. Against the v2.0.0 archive, only `version.hpp` differs, and only in the version comment and `k_patch`. A 64-bit consumer of that download printed `package_consumer ok 131073`. `arm-none-eabi-g++` accepted `find_package(ouroboros 2.0.0)`. `v1.0.0` and `v2.0.0` were not moved.

## Next command

Do not move `v1.0.0`, `v2.0.0`, or `v2.0.1`. Do not open probe 1029. Do not SSH to `pi2b` without authorisation. Do not modify Atlas or any other repository.
