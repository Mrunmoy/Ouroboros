#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrumoy@gmail.com>
#
# Install this tree and consume it with find_package from a 64-bit compiler
# and a 32-bit compiler. SameMajorVersion still accepts 2.0.0 and rejects 3.0.0.

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "${ROOT_DIR}"

prefix="${ROOT_DIR}/build/package-arch/prefix"
work="${ROOT_DIR}/build/package-arch"
rm -rf "${work}"
mkdir -p "${work}"

cmake -S . -B "${work}/stage" -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=20 \
    -DOUROBOROS_BUILD_EXAMPLES=OFF
cmake --install "${work}/stage" --prefix "${prefix}" --component ouroboros

version_file="${prefix}/lib/cmake/ouroboros/ouroborosConfigVersion.cmake"
if [[ ! -f ${version_file} ]]; then
    version_file="${prefix}/lib64/cmake/ouroboros/ouroborosConfigVersion.cmake"
fi
# CMake 3.22 leaves a dead pointer-size check behind if("TRUE"). Later CMake
# omits the check. Either form is architecture independent. A live check is not.
if grep -q 'PACKAGE_VERSION_UNSUITABLE' "${version_file}" && ! grep -q 'if("TRUE")' "${version_file}"; then
    echo "Error: the installed version file is not architecture independent." >&2
    exit 1
fi

probe() {
    local name="$1"
    local request="$2"
    local expect="$3"
    local dir="${work}/probe-${name}"
    mkdir -p "${dir}"
    cat > "${dir}/CMakeLists.txt" << EOF
cmake_minimum_required(VERSION 3.16)
project(probe LANGUAGES CXX)
find_package(ouroboros ${request} CONFIG REQUIRED)
EOF
    set +e
    cmake -S "${dir}" -B "${dir}/build" -DCMAKE_PREFIX_PATH="${prefix}" \
        -DCMAKE_CXX_STANDARD=20 >"${dir}/log" 2>&1
    local status=$?
    set -e
    if [[ ${expect} == ok && ${status} -ne 0 ]]; then
        echo "Error: find_package(${request}) was rejected." >&2
        cat "${dir}/log" >&2
        exit 1
    fi
    if [[ ${expect} == reject && ${status} -eq 0 ]]; then
        echo "Error: find_package(${request}) was accepted." >&2
        exit 1
    fi
}

probe same-major "2.0.0" ok
probe this-version "2.0.1 EXACT" ok
probe next-minor "2.1.0" reject
probe next-major "3.0.0" reject

cmake -S tests/package_consumer -B "${work}/host64" -DCMAKE_PREFIX_PATH="${prefix}" \
    -DCMAKE_CXX_STANDARD=20 -DOUROBOROS_REQUEST=2.0.0
cmake --build "${work}/host64" -j"$(nproc)"
host_out="$("${work}/host64/package_consumer")"
echo "${host_out}"
if [[ ${host_out} != "package_consumer ok 131073" ]]; then
    echo "Error: 64-bit consumer printed '${host_out}'." >&2
    exit 1
fi

cxx=""
object_only=0
flags=()
if [[ -n ${OUROBOROS_ARM32_CXX:-} && -x ${OUROBOROS_ARM32_CXX} ]]; then
    cxx="${OUROBOROS_ARM32_CXX}"
elif command -v arm-linux-gnueabihf-g++ >/dev/null 2>&1; then
    cxx="$(command -v arm-linux-gnueabihf-g++)"
else
    for candidate in \
        /nix/store/dz5r86ziyyqxasvqsf7fzd6ah0qmj095-gcc-arm-embedded-12.3.rel1/bin/arm-none-eabi-g++ \
        /nix/store/8im8fi1g72flhxjqarv43ykdcdjcl5sw-gcc-arm-embedded-15.3.rel1/bin/arm-none-eabi-g++
    do
        if [[ -x ${candidate} ]]; then
            cxx="${candidate}"
            break
        fi
    done
    if [[ -z ${cxx} ]] && command -v arm-none-eabi-g++ >/dev/null 2>&1; then
        cxx="$(command -v arm-none-eabi-g++)"
    fi
fi
if [[ -z ${cxx} ]]; then
    echo "Error: no 32-bit C++ compiler was found." >&2
    exit 1
fi
if [[ ${cxx} == *none-eabi* ]]; then
    object_only=1
    flags=(-DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY
        -DCMAKE_CXX_FLAGS=-ffreestanding\ -fno-exceptions\ -fno-rtti\ -mcpu=cortex-a9\ -marm)
fi
cmake -S tests/package_consumer -B "${work}/arm32" -DCMAKE_PREFIX_PATH="${prefix}" \
    -DCMAKE_CXX_COMPILER="${cxx}" -DCMAKE_CXX_STANDARD=20 -DOUROBOROS_REQUEST=2.0.0 \
    -DOUROBOROS_OBJECT_ONLY="${object_only}" "${flags[@]}"
cmake --build "${work}/arm32" -j"$(nproc)"
echo "[package] 64-bit consumer ran. 32-bit find_package with ${cxx} built."
