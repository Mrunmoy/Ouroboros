#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
#
# Wait until Clio, Atlas, and Aeolus workloads are gone and the load is low,
# then run the four eight-hour campaigns. This process is the launcher. It does
# not require an interactive session. It does not stop other workloads.

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "${ROOT_DIR}"
mkdir -p "${ROOT_DIR}/qualification/evidence"
if [[ -f "${ROOT_DIR}/qualification/evidence/campaigns-distributed" ]]; then
    echo "[endurance] refusing to start. Campaigns are already assigned in campaigns-distributed." >&2
    exit 1
fi
echo $$ > "${ROOT_DIR}/qualification/evidence/launcher.pid"

busy() {
    # pgrep -af prints its own command line, which contains this pattern.
    # Drop that line or the waiter never observes an idle machine.
    local hits
    hits="$(pgrep -af 'clio-soak|test_atlas|aeolus|atlas_fuse' || true)"
    printf '%s\n' "${hits}" | grep -v -e 'pgrep' -e 'endurance_when_idle' | grep -q .
}

load_ok() {
    awk -v load="$(cut -d' ' -f1 /proc/loadavg)" -v cores="$(nproc)" \
        'BEGIN { exit !(load + 0 < cores * 0.5) }'
}

echo "[endurance] waiting for a quiet machine"
while busy || ! load_ok; do
    date -u +%Y-%m-%dT%H:%M:%SZ
    echo "[endurance] busy or load high; sleeping 60s"
    sleep 60
done
if [[ -n "$(git status --porcelain)" ]]; then
    echo "[endurance] refusing to build a dirty tree" >&2
    exit 1
fi

cmake -S . -B build/endurance-freeze -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=20 \
    -DOUROBOROS_BUILD_QUALIFICATION=ON
cmake --build build/endurance-freeze -j"$(nproc)" --target ouroboros_endurance
BIN="${ROOT_DIR}/build/endurance-freeze/qualification/ouroboros_endurance"

STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
OUT="${ROOT_DIR}/qualification/evidence/${STAMP}"
mkdir -p "${OUT}"
git rev-parse HEAD > "${OUT}/revision.txt"
sha256sum "${BIN}" | tee "${OUT}/binary.sha256"
{
    echo "started_utc=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "seconds=28800"
    echo "note=expected full and contention rejects are not successful deliveries"
} > "${OUT}/manifest.txt"

run_one() {
    local mode="$1"
    shift
    nice -n 19 "${BIN}" --mode "${mode}" --seconds 28800 "$@" \
        --output "${OUT}/${mode}.log" > "${OUT}/${mode}.summary" 2>&1 &
    echo $! > "${OUT}/${mode}.pid"
}

run_one spsc --overload
run_one mpsc
run_one spmc
run_one history

echo "[endurance] campaigns started. evidence ${OUT}"
wait
{
    echo "finished_utc=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "summaries:"
    cat "${OUT}"/*.summary
} >> "${OUT}/manifest.txt"
echo "[endurance] finished"
