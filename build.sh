#!/usr/bin/env bash
# build.sh - Configure and build Veldanava across platforms (Linux/macOS/BSD).
#
# Usage:
#   ./build.sh                  # standard build, static core (default)
#   ./build.sh --shared         # build core as a shared library
#   ./build.sh --debug          # Debug build
#   ./build.sh --clean          # nuke build/ before configuring
#   ./build.sh --run <file>     # build then run a .veldanava file
#   ./build.sh -j8              # parallel build with 8 jobs
#
# Requirements: cmake >= 3.16, a C++20-capable compiler (GCC 10+, Clang 12+,
# Apple Clang 13+).

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build"
BUILD_TYPE="Release"
JOBS="$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)"
SHARED_FLAG=""
CLEAN=0
RUN_FILE=""

while [[ $# -gt 0 ]]; do
    case "$1" in
        --shared)  SHARED_FLAG="-DVEL_SHARED_CORE=ON"; shift ;;
        --debug)   BUILD_TYPE="Debug"; shift ;;
        --clean)   CLEAN=1; shift ;;
        -j)        JOBS="$2"; shift 2 ;;
        -j*)       JOBS="${1#-j}"; shift ;;
        --run)     RUN_FILE="$2"; shift 2 ;;
        -h|--help)
            sed -n '2,12p' "$0"
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            exit 1
            ;;
    esac
done

if [[ "${CLEAN}" == "1" ]]; then
    echo "[*] Cleaning ${BUILD_DIR}"
    rm -rf "${BUILD_DIR}"
fi

mkdir -p "${BUILD_DIR}"

echo "[*] Configuring (BUILD_TYPE=${BUILD_TYPE}, shared=${SHARED_FLAG:-OFF})"
cmake -S "${SCRIPT_DIR}" -B "${BUILD_DIR}" \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
    ${SHARED_FLAG}

echo "[*] Building with ${JOBS} jobs"
cmake --build "${BUILD_DIR}" --parallel "${JOBS}"

echo "[+] Build complete. Artifacts:"
ls -1 "${BUILD_DIR}"/veldanc "${BUILD_DIR}"/velrun "${BUILD_DIR}"/running_true_dragon_core 2>/dev/null || true
if [[ -n "${RUN_FILE}" ]]; then
    echo "[*] Running ${RUN_FILE}"
    "${BUILD_DIR}/veldanc" "${RUN_FILE}"
fi
