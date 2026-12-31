#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SCENE="project/universal_showcase/scene.json"
OUT="/tmp/rayseed_preview.png"
PRESET="fast"
WIDTH=""
HEIGHT=""
OUT_W=1280
OUT_H=720
SPP=""
BOUNCES=""
KEEP_RAW=0

while [ $# -gt 0 ]; do
    case "$1" in
        --scene)    SCENE="$2"; shift 2 ;;
        --out)      OUT="$2"; shift 2 ;;
        --preset)   PRESET="$2"; shift 2 ;;
        --width)    WIDTH="$2"; shift 2 ;;
        --height)   HEIGHT="$2"; shift 2 ;;
        --out-w)    OUT_W="$2"; shift 2 ;;
        --out-h)    OUT_H="$2"; shift 2 ;;
        --spp)      SPP="$2"; shift 2 ;;
        --bounces)  BOUNCES="$2"; shift 2 ;;
        --keep-raw) KEEP_RAW=1; shift ;;
        --help|-h)
            echo "Usage: ./scripts/linux/preview_cpu.sh [--scene <path>] [--out <file.png>] [--preset fast|ultra-fast|hq] [--width W --height H --spp N --bounces B]"
            exit 0
            ;;
        *)
            echo "[RaySeed CPU] Unknown flag: $1" >&2
            exit 1
            ;;
    esac
done

case "$PRESET" in
    ultra-fast)
        : "${WIDTH:=640}"; : "${HEIGHT:=360}"; : "${SPP:=16}"; : "${BOUNCES:=5}"
        ;;
    fast)
        : "${WIDTH:=800}"; : "${HEIGHT:=450}"; : "${SPP:=12}"; : "${BOUNCES:=5}"
        ;;
    hq)
        : "${WIDTH:=1280}"; : "${HEIGHT:=720}"; : "${SPP:=32}"; : "${BOUNCES:=7}"
        ;;
    *)
        echo "[RaySeed CPU] Unknown preset: $PRESET (use fast, ultra-fast, or hq)" >&2
        exit 1
        ;;
esac

BIN="$ROOT_DIR/engine/bin/RaySeedCPU"
if [ ! -x "$BIN" ]; then
    echo "[RaySeed CPU] Binary missing; building RaySeedCPU..."
    "$ROOT_DIR/engine/tools/build_cpu_preview.sh"
fi

TMP_PREFIX="/tmp/rayseed_cpu_$$"
trap 'rm -f "${TMP_PREFIX}_raw.ppm" "${TMP_PREFIX}_oidn.ppm"' EXIT

(cd "$ROOT_DIR" && "$BIN" \
    --scene "$SCENE" \
    --width "$WIDTH" \
    --height "$HEIGHT" \
    --spp "$SPP" \
    --bounces "$BOUNCES" \
    --out "$TMP_PREFIX")

if [ -f "${TMP_PREFIX}_oidn.ppm" ]; then
    SRC_PPM="${TMP_PREFIX}_oidn.ppm"
else
    SRC_PPM="${TMP_PREFIX}_raw.ppm"
fi

if [[ "$OUT" == *.png ]] && command -v python3 >/dev/null 2>&1 && python3 -c "import PIL" >/dev/null 2>&1; then
    python3 - "$SRC_PPM" "$OUT" "$OUT_W" "$OUT_H" << 'PY'
import sys
from PIL import Image
src, dst, ow, oh = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
img = Image.open(src)
if img.size != (ow, oh):
    img = img.resize((ow, oh), Image.Resampling.LANCZOS)
img.save(dst)
print(f"[RaySeed CPU] Saved {dst} ({img.size[0]}x{img.size[1]})")
PY
else
    cp "$SRC_PPM" "$OUT"
    echo "[RaySeed CPU] Saved $OUT (raw PPM)"
fi

if [ "$KEEP_RAW" -eq 1 ] && [ -f "${TMP_PREFIX}_raw.ppm" ]; then
    RAW_OUT="${OUT%.*}_raw.ppm"
    cp "${TMP_PREFIX}_raw.ppm" "$RAW_OUT"
fi
