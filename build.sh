#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT_DIR"

SANITIZE=0
WANT_NRD=0
RELEASE=0
CLEAN=0

for arg in "$@"; do
    case "$arg" in
        --sanitize) SANITIZE=1 ;;
        --nrd)      WANT_NRD=1 ;;
        --release)  RELEASE=1 ;;
        --clean)    CLEAN=1 ;;
        --help|-h)
            echo "Usage: ./build.sh [--sanitize] [--nrd] [--release] [--clean]"
            exit 0
            ;;
        *)
            echo "[RaySeed] Unknown argument: $arg" >&2
            exit 1
            ;;
    esac
done

CXX_CMD=()
if command -v clang++ >/dev/null 2>&1; then
    CXX_CMD=(clang++)
elif command -v g++ >/dev/null 2>&1; then
    CXX_CMD=(g++)
elif command -v zig >/dev/null 2>&1; then
    CXX_CMD=(zig c++)
else
    echo "[RaySeed] ERROR: No C++17 compiler found (checked clang++, g++, zig c++)." >&2
    exit 1
fi

BUILD_TAG="dev"
[ "$RELEASE" -eq 1 ] && BUILD_TAG="release"
[ "$SANITIZE" -eq 1 ] && BUILD_TAG="${BUILD_TAG}_asan"
[ "$WANT_NRD" -eq 1 ] && BUILD_TAG="${BUILD_TAG}_nrd"

OBJ_DIR="$ROOT_DIR/engine/build/linux/$BUILD_TAG"
BIN_OUT="$ROOT_DIR/engine/bin/RaySeed"

if [ "$CLEAN" -eq 1 ]; then
    rm -rf "$ROOT_DIR/engine/build/linux"
fi
mkdir -p "$OBJ_DIR" "$ROOT_DIR/engine/bin"

# Scan addons (generates engine/build/addons_registry.inc & addons_sources.txt)
if command -v python3 >/dev/null 2>&1; then
    python3 "$ROOT_DIR/engine/tools/scan_addons.py" --root "$ROOT_DIR"
else
    mkdir -p "$ROOT_DIR/engine/build"
    if [ ! -f "$ROOT_DIR/engine/build/addons_registry.inc" ]; then
        printf '#pragma once\n#include "../include/rayseed_api.h"\nstatic inline void rayseed_init_all_addons(const RaySeedAPI* api) { (void)api; }\n' \
            > "$ROOT_DIR/engine/build/addons_registry.inc"
    fi
    : > "$ROOT_DIR/engine/build/addons_sources.txt"
fi

CXXFLAGS=(
    -std=c++17
    -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
    -Iengine/include
    -Iengine/src
    -Iengine/external
    -Iengine/external/vulkan_include
)
LDFLAGS=(-ldl -lpthread)

if [ "$RELEASE" -eq 1 ]; then
    CXXFLAGS+=(-O3 -DNDEBUG)
elif [ "$SANITIZE" -eq 1 ]; then
    CXXFLAGS+=(-O1)
else
    CXXFLAGS+=(-O2)
fi
if [ "$SANITIZE" -eq 1 ]; then
    CXXFLAGS+=(-g -fno-omit-frame-pointer -fsanitize=address,undefined)
    LDFLAGS+=(-fsanitize=address,undefined)
fi

# Auto-generate procedural PBR texture pack if missing and Python+Pillow are available
if [ ! -f "$ROOT_DIR/engine/assets/pbr/pbr_pack.bin" ] && [ -f "$ROOT_DIR/engine/assets/pbr/build_pbr_pack.py" ]; then
    if command -v python3 >/dev/null 2>&1 && python3 -c "import PIL" >/dev/null 2>&1; then
        echo "[RaySeed] Generating engine/assets/pbr/pbr_pack.bin..."
        python3 "$ROOT_DIR/engine/assets/pbr/build_pbr_pack.py"
    fi
fi

# Optional NVIDIA NRD linking (if built in engine/external/nrd)
NRD_ROOT="$ROOT_DIR/engine/external/nrd"
NRD_LIB=""
for cand in \
    "$NRD_ROOT/_Bin/Release/libNRD.so" \
    "$NRD_ROOT/_Bin/Release/libNRD.a" \
    "$NRD_ROOT/build/libNRD.so" \
    "$NRD_ROOT/build/libNRD.a" \
    "$NRD_ROOT/_Bin/libNRD.so" \
    "$NRD_ROOT/_Bin/libNRD.a"; do
    if [ -f "$cand" ]; then
        NRD_LIB="$cand"
        break
    fi
done

if [ -n "$NRD_LIB" ] && [ -f "$NRD_ROOT/Include/NRD.h" ]; then
    echo "[RaySeed] Enabling NVIDIA NRD ($NRD_LIB)"
    CXXFLAGS+=(-DRAYSEED_ENABLE_NRD "-I$NRD_ROOT/Include")
    LDFLAGS+=("$NRD_LIB")
    if [[ "$NRD_LIB" == *.so ]]; then
        NRD_LIB_DIR="$(dirname "$NRD_LIB")"
        LDFLAGS+=("-Wl,-rpath,$NRD_LIB_DIR")
    fi
elif [ "$WANT_NRD" -eq 1 ]; then
    echo "[RaySeed] WARNING: --nrd requested, but NRD library not found in engine/external/nrd/."
    echo "[RaySeed] Run ./engine/tools/setup_nrd.sh first — building with SVGF fallback."
fi

compile_obj() {
    local src="$1"
    local obj="$2"
    shift 2
    local need=0
    if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ]; then
        need=1
    else
        # Recompile main.cpp if any core header changed
        if [[ "$src" == *"main.cpp" ]]; then
            for hdr in engine/src/*.hpp engine/include/*.h engine/build/addons_registry.inc; do
                if [ -f "$hdr" ] && [ "$hdr" -nt "$obj" ]; then
                    need=1
                    break
                fi
            done
        fi
    fi
    if [ "$need" -eq 1 ]; then
        echo "  [CXX] $src"
        "${CXX_CMD[@]}" "${CXXFLAGS[@]}" "$@" -c "$src" -o "$obj"
    fi
}

echo "[RaySeed] Building Linux native binary (${CXX_CMD[*]}, mode=$BUILD_TAG)..."
OBJS=()

MAIN_OBJ="$OBJ_DIR/main.o"
compile_obj "$ROOT_DIR/engine/src/main.cpp" "$MAIN_OBJ"
OBJS+=("$MAIN_OBJ")

if [ -f "$ROOT_DIR/engine/build/addons_sources.txt" ]; then
    while IFS='|' read -r aid asrc; do
        [ -z "$aid" ] && continue
        [ -z "$asrc" ] && continue
        asrc="${asrc%$'\r'}"
        [ -f "$asrc" ] || continue
        base="$(basename "$asrc")"
        aobj="$OBJ_DIR/addon_${aid}_${base}.o"
        compile_obj "$asrc" "$aobj"
        OBJS+=("$aobj")
    done < "$ROOT_DIR/engine/build/addons_sources.txt"
fi

echo "  [LINK] $BIN_OUT"
"${CXX_CMD[@]}" "${OBJS[@]}" -o "$BIN_OUT" "${LDFLAGS[@]}"
echo "[RaySeed] Build complete: $BIN_OUT"
