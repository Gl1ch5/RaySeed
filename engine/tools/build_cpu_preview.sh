#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OIDN_DIR=""
for cand in "$ROOT_DIR/engine/external/oidn" "/opt/oidn" "/usr/local"; do
    if [ -f "$cand/include/OpenImageDenoise/oidn.h" ] && [ -f "$cand/lib/libOpenImageDenoise.so" ]; then
        OIDN_DIR="$cand"
        break
    fi
done

if [ -z "$OIDN_DIR" ]; then
    echo "[RaySeed CPU] OIDN not found. Run: ./engine/tools/setup_oidn.sh" >&2
    exit 1
fi

CXX_BIN=""
if command -v g++ >/dev/null 2>&1; then
    CXX_BIN="g++"
elif command -v clang++ >/dev/null 2>&1; then
    CXX_BIN="clang++"
else
    echo "[RaySeed CPU] ERROR: No C++17 compiler found (g++ or clang++)." >&2
    exit 1
fi

mkdir -p "$ROOT_DIR/engine/bin"
echo "[RaySeed CPU] Building engine/bin/RaySeedCPU ($CXX_BIN, OIDN=$OIDN_DIR)..."
"$CXX_BIN" -std=c++17 -O3 -fopenmp -march=native \
    -I"$ROOT_DIR/engine/include" \
    -I"$ROOT_DIR/engine/src" \
    -I"$ROOT_DIR/engine/external" \
    -I"$OIDN_DIR/include" \
    "$ROOT_DIR/engine/src/cpu_preview.cpp" \
    -L"$OIDN_DIR/lib" -Wl,-rpath,"$OIDN_DIR/lib" -lOpenImageDenoise -lpthread -ldl \
    -o "$ROOT_DIR/engine/bin/RaySeedCPU"

echo "[RaySeed CPU] Build complete: $ROOT_DIR/engine/bin/RaySeedCPU"
