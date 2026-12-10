# Engineering journal

Read this before editing. Update it before stopping. Do not push, tag, or publish.

Last updated: 2026-12-10 after the v2 host, sanitizer, package, ARM, and QEMU runs.

## Current commits

Published history and the tag `v1.0.0` (`df296508079fc47de9775cf9f027ac03c9cdbae9`) are unchanged. Local `main` is ahead of `origin/main` and has not been pushed.

| Commit | Subject |
|---|---|
| `4fed4da` | Add Windows and macOS CI jobs (#8) — last published commit |
| `f657ffa` | fix(ring): stop capacity-one overwrite and bound CAS retries |
| `23fcd50` | feat(api): add C++20 zero-copy queues and circular history |
| `7ab380a` | build: add canonical scripts, examples, and host qualification |
| `23e5154` | feat(api)!: replace the legacy rings with the C++20 v2 surface |

Uncommitted work after `23e5154` is the QEMU smoke fix, README, banner, clang-tidy, and the release workflow's real `gh release create` step. Commit that before ending the session.

Proposed release is **v2.0.0**. The v1 camelCase headers in `inc/` were removed because Aether will be redesigned and no longer needs them. Do not restore them. Do not move `v1.0.0`.

## What passed

- `./tools/build.sh debug` — 53/53, including two 2.5 s DAQ stalls at 160 KiB/s (8.00 s each case). Lossless at 32768 records. Explicit full at 4096. `accepted + rejected == attempted`.
- `./tools/build.sh sanitizers` — ASan+UBSan, 28/28. The shared-memory fork test passed under ASan.
- `./tools/build.sh consume` — installed package, `consume_package ok 131072` (`k_packed` for 2.0.0).
- `./tools/build.sh arm` — Nix GCC ARM Embedded 12.3.1, not a PATH lookup. Objects for Cortex-M0, M4, M7, and R5. `check_no_alloc.py` passed on the M4 instantiation object. Text sizes of the compact size harness: M0 380, M4/M7/R5 384. These are object sizes, not a whole-firmware budget.
- `./tools/build.sh emulate` — `qemu-system-arm` 8.2.7 from the Nix store, machine `netduinoplus2`, semihosting exit after a compact SPSC push/pop. This is not DMA or peripheral qualification.
- Footprint command output is in the README table. Re-run `build/host-debug/qualification/ouroboros_footprint` to reproduce it.

## Toolchains that exist off PATH

- ARM: `/nix/store/dz5r86ziyyqxasvqsf7fzd6ah0qmj095-gcc-arm-embedded-12.3.rel1/bin/arm-none-eabi-g++`
- Also present: gcc-arm-embedded 15.3 at `/nix/store/8im8fi1g72flhxjqarv43ykdcdjcl5sw-gcc-arm-embedded-15.3.rel1/bin/arm-none-eabi-g++`
- QEMU: `/nix/store/b3y5973cmdf67x82053m46ly2g04d69r-qemu-8.2.7/bin/qemu-system-arm` and `qemu-aarch64`
- AArch64 compiler: `/nix/store/9i3g254ixs9pbcr3c2n5ld3rdbjrvjii-aarch64-unknown-linux-gnu-gcc-wrapper-13.3.0/bin/aarch64-unknown-linux-gnu-g++`
- `west` is `/home/mrumoy/.local/bin/west`
- Zephyr tree: `/home/mrumoy/ncs/v3.2.4/zephyr`
- ThreadX tree: `/home/mrumoy/sandbox/embedded/rtos/threadx`
- FreeRTOS tree: `/home/mrumoy/sandbox/embedded/stm32f407-threadx/targets/freertos`

`tools/build.sh` searches these Nix paths. A missing required tool must exit non-zero and write `build/limitations/`. Do not turn that back into a successful skip.

## Not done

1. Clang host preset and TSan. Command: `./tools/build.sh clang` then `./tools/build.sh tsan`. The history test starts a writer thread; TSan may report the unsynchronized history cursors. If it does, that is a real finding: history is one writer and one snapshot, not a concurrent algorithm. Do not silence it. Either keep the test single-threaded or add a real synchronization protocol and document it.
2. Fuzz execution. Targets are `test/fuzz/Fuzz*.cpp` on the v2 types. Build with `-DOUROBOROS_BUILD_FUZZ=ON` and Clang, as `pages.yml` does. They have not been run.
3. `./tools/build.sh arm64` compiles an object and does not execute it. Run it and record that execution is still missing unless qemu-aarch64 user-mode is wired to a linked binary.
4. Real FreeRTOS, ThreadX, and Zephyr runtime. The examples of those names are host critical-section stand-ins. Zephyr native_sim is the practical next runtime: `ZEPHYR_BASE=/home/mrumoy/ncs/v3.2.4/zephyr` and `west`. Do not modify Chronos, Mnemosyne, Hephaestus, or the RTOS trees.
5. Eight-hour endurance. Binary: `build/host-debug/qualification/ouroboros_endurance` or a Release build from the freeze commit. Do not start it while these are running:
   - Clio: pid 1622501 `/home/mrumoy/sandbox/cpp/clio-soak-c911e61aaa36 --workload mixed-endurance --seconds 28800`
   - Atlas fuse test pid 329819 was also present
   Command, once the machine is free, from a Release binary pinned to the freeze commit:

```bash
OUROBOROS_SOAK_SECONDS=28800 ./tools/build.sh soak
```

   That launches spsc (with overload), mpsc, spmc, and history sequentially in one process each, same ring for the whole mode. For parallel campaigns, run four processes with separate `--output` files under `qualification/evidence/<utc>/` and `nice`/`chrt -i`. Record `git rev-parse HEAD`, `sha256sum` of the binary, elapsed time, delivered, rejected, unexpected, integrity, ordering. Expected full/contention rejects are not successful deliveries. A 30 s soak is not endurance evidence.
6. `./tools/build.sh benchmark` against Boost, FreeRTOS stream buffers, or Zephyr has not been run. The Google Benchmark target is `bench/perf/RingBufferBench.cpp` (copy versus zero-copy, MPSC, SPMC). `pages.yml` is updated to compile the ARM size file as C++20 from `include/`. It has not been executed on GitHub.
7. `.clang-tidy` exists and has not been run. `clang-tidy` may be absent from PATH.
8. Feature freeze for endurance is not declared until clang, TSan, and the fuzz build have been seen.

## Contracts that must stay

- No heap, exceptions, or RTTI on the core path. No MPMC, variable-length records, priority queues, or blocking waits.
- SPSC: one write reservation and one read reservation. External ownership is not rewound by `cancel`.
- MPSC/SPMC are not lock-free and not wait-free.
- `irq_mask` is not multicore synchronization.
- Shared memory has no pointers. `attach` does not reset. Linux memfd success is not a universal IPC claim.
- Publication stays off unless `OUROBOROS_RELEASE_PUBLISH=1` after owner approval. The release workflow's final step calls `gh release create` only in that case.

## Next command

Commit the README, banner, QEMU smoke, and this journal. Then run `./tools/build.sh clang`. Do not start the eight-hour soak while the Clio endurance process is alive.
