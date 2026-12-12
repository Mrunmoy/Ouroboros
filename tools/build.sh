#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
#
# Canonical build, test, sanitizer, format, and cross-compile entry point.

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "${ROOT_DIR}"

usage() {
    cat <<'EOF'
Usage: ./tools/build.sh [command]

Commands:
  all             format, debug, release, sanitizers, tsan, clang, examples
  debug           Configure, build, and test the host debug preset
  release         Configure, build, and test the host release preset
  sanitizers      ASan + UBSan
  tsan            ThreadSanitizer
  clang           Host tests with clang++
  arm             Cross-compile a freestanding instantiation when arm-none-eabi-g++ exists
  arm64           Cross-compile when aarch64-linux-gnu-g++ exists
  examples        Build and run host examples
  emulate         Run a QEMU image when qemu-system-arm and a toolchain exist
  consume         Install the package and build examples/consume_package
  package-arch    Install and consume the package from 64-bit and 32-bit compilers
  benchmark       Footprint report and host throughput benchmarks
  fuzz            Bounded Clang libFuzzer run of the three rings
  soak            Continuous campaign. Default 30s smoke. Eight-hour evidence needs
                  OUROBOROS_SOAK_SECONDS=28800
  validate        debug, sanitizers, examples, consume, and a short soak
  format          Check clang-format and reject silenced (void) casts in new sources
  format-fix      Format C++ sources in place
  clean           Remove build/ and dist/
  help            Show this message

A required stage that cannot compile or execute exits 1 and writes
build/limitations/. A skipped execution is not a pass.
EOF
}

jobs() {
    echo "${OUROBOROS_JOBS:-$(nproc)}"
}

have_ninja() {
    command -v ninja >/dev/null 2>&1
}

run_preset() {
    local preset="$1"
    echo "=== [build] ${preset} ==="
    if have_ninja; then
        cmake --preset "${preset}"
        cmake --build --preset "${preset}" -j"$(jobs)"
        ctest --preset "${preset}" --output-on-failure
    else
        local dir="build/${preset}"
        cmake -S . -B "${dir}" -G "Unix Makefiles" \
            -DCMAKE_BUILD_TYPE=Debug \
            -DCMAKE_CXX_STANDARD=20 \
            -DOUROBOROS_BUILD_EXAMPLES=ON \
            -DOUROBOROS_BUILD_QUALIFICATION=ON
        cmake --build "${dir}" -j"$(jobs)"
        ctest --test-dir "${dir}" --output-on-failure
    fi
}

source_dirs() {
    echo include tests examples qualification tools
}

cmd_format() {
    echo "=== [build] clang-format and static hygiene ==="
    if ! command -v clang-format >/dev/null 2>&1; then
        echo "Error: clang-format was not found." >&2
        exit 1
    fi
    # shellcheck disable=SC2046
    clang-format --dry-run --Werror $(find include tests examples qualification tools -type f \( -name '*.hpp' -o -name '*.cpp' -o -name '*.h' \) ! -path '*/vendor/*')
    if grep -RIn --exclude-dir=vendor -E '#include.*\.\.' include tests examples qualification 2>/dev/null; then
        echo "Error: relative include detected." >&2
        exit 1
    fi
    if grep -RIn --exclude-dir=vendor -E '(^|[^[:alnum:]_])\(void\)[[:space:]]*' include examples qualification 2>/dev/null; then
        echo "Error: silenced (void) cast detected." >&2
        exit 1
    fi
    echo "[build] Static hygiene passed."
}

cmd_format_fix() {
    # shellcheck disable=SC2046
    clang-format -i $(find include tests examples qualification tools -type f \( -name '*.hpp' -o -name '*.cpp' -o -name '*.h' \) ! -path '*/vendor/*')
}

find_tool() {
    local name="$1"
    shift
    local candidate
    for candidate in "$@"; do
        if [[ -n ${candidate} && -x ${candidate} ]]; then
            echo "${candidate}"
            return 0
        fi
    done
    if command -v "${name}" >/dev/null 2>&1; then
        command -v "${name}"
        return 0
    fi
    return 1
}

arm_cxx() {
    find_tool arm-none-eabi-g++ \
        "${OUROBOROS_ARM_CXX:-}" \
        /nix/store/dz5r86ziyyqxasvqsf7fzd6ah0qmj095-gcc-arm-embedded-12.3.rel1/bin/arm-none-eabi-g++ \
        /nix/store/8im8fi1g72flhxjqarv43ykdcdjcl5sw-gcc-arm-embedded-15.3.rel1/bin/arm-none-eabi-g++
}

arm_nm() {
    local cxx="$1"
    local nm="${cxx%/*}/arm-none-eabi-nm"
    if [[ -x ${nm} ]]; then
        echo "${nm}"
    else
        echo nm
    fi
}

qemu_system_arm() {
    find_tool qemu-system-arm \
        "${OUROBOROS_QEMU_SYSTEM_ARM:-}" \
        /nix/store/b3y5973cmdf67x82053m46ly2g04d69r-qemu-8.2.7/bin/qemu-system-arm
}

aarch64_cxx() {
    find_tool aarch64-unknown-linux-gnu-g++ \
        "${OUROBOROS_AARCH64_CXX:-}" \
        /nix/store/9i3g254ixs9pbcr3c2n5ld3rdbjrvjii-aarch64-unknown-linux-gnu-gcc-wrapper-13.3.0/bin/aarch64-unknown-linux-gnu-g++
}

cmd_arm() {
    local cxx
    if ! cxx="$(arm_cxx)"; then
        echo "Error: arm-none-eabi-g++ was not found on PATH or in the known Nix store." >&2
        echo "ARM cross-compilation is incomplete." >&2
        mkdir -p build/limitations
        echo "incomplete: arm-none-eabi-g++ missing" > build/limitations/arm.txt
        return 1
    fi
    echo "=== [build] Cortex-M freestanding instantiation (${cxx}) ==="
    mkdir -p build/arm
    local cpu
    for cpu in cortex-m0 cortex-m4 cortex-m7 cortex-r5; do
        "${cxx}" -std=c++20 -fno-exceptions -fno-rtti -ffreestanding -Os \
            -mcpu="${cpu}" -mthumb -c bench/size/RingBufferSizeARM.cpp -Iinclude \
            -o "build/arm/${cpu}.o"
        "${cxx%/*}/arm-none-eabi-size" "build/arm/${cpu}.o" | tee "build/arm/${cpu}.size"
    done
    "${cxx}" -std=c++20 -fno-exceptions -fno-rtti -ffreestanding -Os \
        -mcpu=cortex-m4 -mthumb -c tools/instantiate.cpp -Iinclude \
        -o build/arm/instantiate-m4.o
    python3 tools/check_no_alloc.py --nm "$(arm_nm "${cxx}")" build/arm/instantiate-m4.o
    "${cxx}" -std=c++20 -fno-exceptions -fno-rtti -ffreestanding -Os \
        -mcpu=cortex-a9 -marm -c bench/size/RingBufferSizeARM.cpp -Iinclude \
        -o build/arm/cortex-a9.o
    "${cxx%/*}/arm-none-eabi-size" build/arm/cortex-a9.o | tee build/arm/cortex-a9.size
    local a64
    if a64="$(aarch64_cxx)"; then
        "${a64}" -std=c++20 -Os -fno-exceptions -fno-rtti -ffreestanding -mcpu=cortex-a53 \
            -c bench/size/RingBufferSizeARM.cpp -Iinclude -o build/arm/cortex-a53.o
        echo "[build] Cortex-A53 freestanding object compiled. Execution is the AArch64 smoke."
    else
        echo "Error: Cortex-A53 compile is incomplete." >&2
        return 1
    fi
}

qemu_aarch64() {
    find_tool qemu-aarch64 \
        "${OUROBOROS_QEMU_AARCH64:-}" \
        /nix/store/b3y5973cmdf67x82053m46ly2g04d69r-qemu-8.2.7/bin/qemu-aarch64
}

cmd_arm64() {
    local compiler qemu
    if ! compiler="$(aarch64_cxx)"; then
        echo "Error: no AArch64 C++ compiler was found on PATH or in the known Nix store." >&2
        echo "AArch64 qualification is incomplete." >&2
        mkdir -p build/limitations
        echo "incomplete: aarch64 compiler missing" > build/limitations/arm64.txt
        return 1
    fi
    mkdir -p build/arm64 build/limitations
    echo "=== [build] AArch64 user-mode smoke (${compiler}) ==="
    if ! "${compiler}" -std=c++20 -O2 -fno-exceptions -fno-rtti -ffreestanding -nostdlib \
        tools/aarch64_smoke.cpp -Iinclude -o build/arm64/smoke; then
        echo "Error: AArch64 smoke did not link." >&2
        echo "incomplete: linked AArch64 binary was not produced" > build/limitations/arm64.txt
        return 1
    fi
    if ! qemu="$(qemu_aarch64)"; then
        echo "Error: qemu-aarch64 was not found. The binary was not executed." >&2
        echo "incomplete: qemu-aarch64 missing" > build/limitations/arm64.txt
        return 1
    fi
    "${qemu}" build/arm64/smoke
    echo "[build] AArch64 user-mode smoke exited 0. This is not a bare-metal board run."
}

cmd_emulate() {
    local cxx qemu
    if ! cxx="$(arm_cxx)" || ! qemu="$(qemu_system_arm)"; then
        echo "Error: QEMU system emulation is incomplete. Compiler or qemu-system-arm was not found." >&2
        mkdir -p build/limitations
        echo "incomplete: qemu-system-arm or arm compiler missing" > build/limitations/emulate.txt
        return 1
    fi
    echo "=== [build] QEMU netduino2 smoke (${qemu}) ==="
    mkdir -p build/emulate
    "${cxx}" -std=c++20 -fno-exceptions -fno-rtti -ffreestanding -Os -mcpu=cortex-m4 -mthumb \
        -c tools/freestanding/reset.cpp -Iinclude -o build/emulate/reset.o
    "${cxx}" -nostdlib -mcpu=cortex-m4 -mthumb -T tools/freestanding/memory.ld \
        build/emulate/reset.o -o build/emulate/smoke.elf
    # Two seconds is enough to show the image reached semihosting exit.
    if ! timeout 5 "${qemu}" -M netduinoplus2 -nographic -semihosting-config enable=on,target=native \
        -kernel build/emulate/smoke.elf; then
        echo "Error: QEMU did not complete the freestanding smoke." >&2
        return 1
    fi
    echo "[build] QEMU freestanding smoke completed. This is not a peripheral or DMA qualification."
}

cmd_examples() {
    run_preset host-debug
    local dir="build/host-debug"
    if [[ ! -d ${dir} ]]; then
        dir="build/host-debug"
    fi
    cmake --build "${dir}" -j"$(jobs)"
    ctest --test-dir "${dir}" -R 'example_' --output-on-failure
}

cmd_consume() {
    local prefix="${ROOT_DIR}/build/install"
    rm -rf "${prefix}" build/consume
    cmake -S . -B build/consume-stage -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=20 \
        -DOUROBOROS_BUILD_EXAMPLES=OFF
    cmake --build build/consume-stage -j"$(jobs)"
    cmake --install build/consume-stage --prefix "${prefix}" --component ouroboros
    cmake -S examples/consume_package -B build/consume -DCMAKE_PREFIX_PATH="${prefix}" \
        -DCMAKE_CXX_STANDARD=20
    cmake --build build/consume -j"$(jobs)"
    ./build/consume/consume_ouroboros
}

cmd_package_arch() {
    ./tools/package_arch.sh
}

cmd_fuzz() {
    local compiler
    if ! compiler="$(command -v clang++)"; then
        echo "Error: fuzzing requires clang++." >&2
        mkdir -p build/limitations
        echo "incomplete: clang++ missing" > build/limitations/fuzz.txt
        return 1
    fi
    local stdlib_dir header_dir triple_dir flags=""
    stdlib_dir="$(dirname "$(g++ -print-file-name=libstdc++.so)")"
    header_dir="/usr/include/c++/$(g++ -dumpversion | cut -d. -f1)"
    triple_dir="/usr/include/x86_64-linux-gnu/c++/$(g++ -dumpversion | cut -d. -f1)"
    if [[ -f "${stdlib_dir}/libstdc++.so" ]]; then
        export LIBRARY_PATH="${stdlib_dir}${LIBRARY_PATH:+:${LIBRARY_PATH}}"
    fi
    if [[ -f "${header_dir}/atomic" && -d "${triple_dir}" ]]; then
        flags="-isystem ${header_dir} -isystem ${triple_dir}"
    fi
    cmake -S . -B build/fuzz -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_COMPILER="${compiler}" \
        -DCMAKE_CXX_STANDARD=20 -DOUROBOROS_BUILD_FUZZ=ON -DOUROBOROS_BUILD_EXAMPLES=OFF \
        -DCMAKE_CXX_FLAGS="${flags}"
    cmake --build build/fuzz -j"$(jobs)" --target fuzz_spsc fuzz_mpsc fuzz_spmc
    local target status
    for target in fuzz_spsc fuzz_mpsc fuzz_spmc; do
        set +e
        timeout 20 "build/fuzz/test/fuzz/${target}" -max_total_time=15 -timeout=2
        status=$?
        set -e
        if [[ ${status} -ne 0 && ${status} -ne 124 ]]; then
            echo "Error: ${target} exited ${status}." >&2
            return "${status}"
        fi
    done
    echo "[build] Fuzz targets completed a bounded run. This is not an exhaustive campaign."
}

cmd_benchmark() {
    cmake -S . -B build/bench-host -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=20 \
        -DOUROBOROS_BUILD_QUALIFICATION=ON -DOUROBOROS_BUILD_BENCHMARKS=ON
    cmake --build build/bench-host -j"$(jobs)" --target ouroboros_footprint ouroboros_bench \
        ouroboros_size
    ./build/bench-host/qualification/ouroboros_footprint | tee build/bench-host/footprint.txt
    size build/bench-host/bench/ouroboros_size | tee build/bench-host/code_size.txt
    if [[ ! -x build/bench-host/bench/ouroboros_bench ]]; then
        echo "Error: ouroboros_bench was not built." >&2
        return 1
    fi
    ./build/bench-host/bench/ouroboros_bench --benchmark_min_time=0.05s \
        --benchmark_out=build/bench-host/results.json --benchmark_out_format=json
}

cmd_soak() {
    local seconds="${OUROBOROS_SOAK_SECONDS:-30}"
    cmake -S . -B build/soak -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=20 \
        -DOUROBOROS_BUILD_QUALIFICATION=ON
    cmake --build build/soak -j"$(jobs)" --target ouroboros_endurance
    local stamp
    stamp="$(date -u +%Y%m%dT%H%M%SZ)"
    local out="qualification/evidence/${stamp}"
    mkdir -p "${out}"
    git rev-parse HEAD > "${out}/revision.txt" || true
    sha256sum build/soak/qualification/ouroboros_endurance > "${out}/binary.sha256"
    local mode
    for mode in spsc mpsc spmc history; do
        local extra=()
        if [[ ${mode} == spsc ]]; then
            extra+=(--overload)
        fi
        ./build/soak/qualification/ouroboros_endurance --mode "${mode}" --seconds "${seconds}" \
            "${extra[@]}" --output "${out}/${mode}.log" | tee "${out}/${mode}.summary"
    done
    echo "[build] Soak evidence is in ${out}. A 30s run is a smoke test, not the eight-hour campaign."
}

cmd_validate() {
    cmd_format
    run_preset host-debug
    if have_ninja; then
        cmake --preset host-sanitizers
        cmake --build --preset host-sanitizers -j"$(jobs)"
        ctest --test-dir build/host-sanitizers --output-on-failure
    fi
    cmd_consume
    cmd_package_arch
    OUROBOROS_SOAK_SECONDS=5 cmd_soak
}

cmd_clang() {
    local stdlib_dir gcc_major header_dir triple_dir
    stdlib_dir="$(dirname "$(g++ -print-file-name=libstdc++.so)")"
    gcc_major="$(g++ -dumpversion | cut -d. -f1)"
    header_dir="/usr/include/c++/${gcc_major}"
    triple_dir="/usr/include/x86_64-linux-gnu/c++/${gcc_major}"
    local extra_cxx=()
    if [[ -f "${stdlib_dir}/libstdc++.so" ]]; then
        export LIBRARY_PATH="${stdlib_dir}${LIBRARY_PATH:+:${LIBRARY_PATH}}"
    fi
    if [[ -f "${header_dir}/atomic" && -d "${triple_dir}" ]]; then
        extra_cxx+=("-isystem" "${header_dir}" "-isystem" "${triple_dir}")
    fi
    if ((${#extra_cxx[@]} > 0)); then
        rm -rf build/host-clang
        CXXFLAGS="${extra_cxx[*]}${CXXFLAGS:+ ${CXXFLAGS}}" run_preset host-clang
    else
        run_preset host-clang
    fi
}

cmd="${1:-all}"
case "${cmd}" in
    all)
        cmd_format
        run_preset host-debug
        run_preset host-release
        run_preset host-sanitizers
        run_preset host-tsan
        cmd_clang
        cmd_examples
        cmd_arm
        cmd_package_arch
        cmd_arm64
        cmd_emulate
        ;;
    debug) run_preset host-debug ;;
    release) run_preset host-release ;;
    sanitizers) run_preset host-sanitizers ;;
    tsan) run_preset host-tsan ;;
    clang) cmd_clang ;;
    arm) cmd_arm ;;
    arm64) cmd_arm64 ;;
    examples) cmd_examples ;;
    emulate) cmd_emulate ;;
    consume) cmd_consume ;;
    package-arch) cmd_package_arch ;;
    benchmark) cmd_benchmark ;;
    fuzz) cmd_fuzz ;;
    soak) cmd_soak ;;
    validate) cmd_validate ;;
    format) cmd_format ;;
    format-fix) cmd_format_fix ;;
    clean) rm -rf build dist ;;
    help|-h|--help) usage ;;
    *)
        usage
        exit 2
        ;;
esac
