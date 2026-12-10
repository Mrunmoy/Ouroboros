#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
#
# Build the ThreadX Linux port into this repository's build directory and run
# one queue transfer. The ThreadX tree is only read.

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
TX_DIR="${OUROBOROS_THREADX_DIR:-/home/mrumoy/sandbox/embedded/rtos/threadx}"
OUT="${ROOT_DIR}/build/threadx"
LIST="${TX_DIR}/ports/linux/gnu/example_build/file_list.mk"

if [[ ! -f "${LIST}" ]]; then
    echo "Error: ThreadX Linux port was not found at ${TX_DIR}." >&2
    echo "incomplete: threadx sources missing" > "${ROOT_DIR}/build/limitations/threadx.txt"
    exit 1
fi

mkdir -p "${OUT}/obj"
mapfile -t LINUX_SRCS < <(awk '/^LINUX_SRCS/,/^$/' "${LIST}" | sed -n 's/.*\(tx_.*\.c\).*/\1/p')
mapfile -t GENERIC_SRCS < <(awk '/^GENERIC_SRCS/,/^$/' "${LIST}" | sed -n 's/.*\(tx.*\.c\).*/\1/p')

CFLAGS=(-g -fPIC -pthread -Wall -Werror -D_GNU_SOURCE -DTX_LINUX_DEBUG_ENABLE \
    -DTX_LINUX_MULTI_CORE -DTX_LINUX_NO_SET_STACK \
    -I"${TX_DIR}/common/inc" -I"${TX_DIR}/ports/linux/gnu/inc")

for source in "${LINUX_SRCS[@]}"; do
    gcc "${CFLAGS[@]}" -c "${TX_DIR}/ports/linux/gnu/src/${source}" -o "${OUT}/obj/${source%.c}.o"
done
for source in "${GENERIC_SRCS[@]}"; do
    gcc "${CFLAGS[@]}" -c "${TX_DIR}/common/src/${source}" -o "${OUT}/obj/${source%.c}.o"
done

g++ -std=c++20 -fno-exceptions -fno-rtti -pthread -Wall -Wextra -Werror \
    -I"${ROOT_DIR}/include" -I"${TX_DIR}/common/inc" -I"${TX_DIR}/ports/linux/gnu/inc" \
    "${ROOT_DIR}/examples/threadx_linux/main.cpp" "${OUT}/obj/"*.o \
    -ldl -lrt -o "${OUT}/ouroboros_threadx"

timeout 15 "${OUT}/ouroboros_threadx"
echo "[threadx] Linux-port transfer completed"
