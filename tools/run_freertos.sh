#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
#
# Build the pinned FreeRTOS GCC POSIX port into this repository's build
# directory and run one queue transfer. The kernel checkout is not committed.

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
KERNEL="${OUROBOROS_FREERTOS_KERNEL_DIR:-${ROOT_DIR}/build/external/FreeRTOS-Kernel}"
OUT="${ROOT_DIR}/build/freertos"
PIN="c47de1b5fa835d94dca33d393ff0cd9a24fa4945"

if [[ ! -f "${KERNEL}/tasks.c" ]]; then
    mkdir -p "${ROOT_DIR}/build/limitations" "${KERNEL}"
    git init -q "${KERNEL}"
    git -C "${KERNEL}" remote add origin https://github.com/FreeRTOS/FreeRTOS-Kernel.git
    git -C "${KERNEL}" fetch -q --depth 1 origin "${PIN}"
    git -C "${KERNEL}" checkout -q --detach FETCH_HEAD
fi

HEAD="$(git -C "${KERNEL}" rev-parse HEAD)"
if [[ "${HEAD}" != "${PIN}" ]]; then
    echo "Error: FreeRTOS-Kernel is ${HEAD}, expected ${PIN}." >&2
    exit 1
fi

mkdir -p "${OUT}"
INC=(-I"${KERNEL}/include" -I"${KERNEL}/portable/ThirdParty/GCC/Posix" \
    -I"${KERNEL}/portable/ThirdParty/GCC/Posix/utils" \
    -I"${ROOT_DIR}/examples/freertos_posix" -I"${ROOT_DIR}/include")
CFLAGS=(-std=c11 -Wall -Wextra -Werror -pthread "${INC[@]}")

gcc "${CFLAGS[@]}" -D_GNU_SOURCE -c "${KERNEL}/tasks.c" -o "${OUT}/tasks.o"
gcc "${CFLAGS[@]}" -c "${KERNEL}/list.c" -o "${OUT}/list.o"
gcc "${CFLAGS[@]}" -c "${KERNEL}/queue.c" -o "${OUT}/queue.o"
gcc "${CFLAGS[@]}" -c "${KERNEL}/portable/MemMang/heap_4.c" -o "${OUT}/heap_4.o"
gcc "${CFLAGS[@]}" -c "${KERNEL}/portable/ThirdParty/GCC/Posix/port.c" -o "${OUT}/port.o"
gcc "${CFLAGS[@]}" -D_GNU_SOURCE -c "${KERNEL}/portable/ThirdParty/GCC/Posix/utils/wait_for_event.c" \
    -o "${OUT}/wait_for_event.o"
g++ -std=c++20 -fno-exceptions -fno-rtti -Wall -Wextra -Werror -pthread "${INC[@]}" \
    "${ROOT_DIR}/examples/freertos_posix/main.cpp" "${OUT}/"*.o -o "${OUT}/ouroboros_freertos"

timeout 20 "${OUT}/ouroboros_freertos"
echo "[freertos] POSIX-port transfer completed at ${HEAD}"
