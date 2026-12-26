#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
BIN_DIR="$ROOT_DIR/engine/bin"

SDK=""
UNINSTALL=0
DRY_RUN=0

usage() {
    cat <<'USAGE'
Usage: setup_sdk_linux.sh --sdk <fsr|xess|mfg-unlocker|reflex2> [--uninstall] [--dry-run] [--help]

Manages optional third-party runtime libraries in engine/bin/ (git-ignored).
Core RaySeed builds and runs without any optional SDKs installed.
USAGE
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --sdk)       SDK="${2:-}"; shift 2 ;;
        --uninstall) UNINSTALL=1; shift ;;
        --dry-run)   DRY_RUN=1; shift ;;
        -h|--help)   usage; exit 0 ;;
        *)           echo "[RaySeed SDK] Unknown option: $1" >&2; usage; exit 1 ;;
    esac
done

if [[ -z "$SDK" ]]; then
    usage
    exit 0
fi

mkdir -p "$BIN_DIR"

case "$SDK" in
    fsr)
        echo "[RaySeed FSR Linux] Target directory: $BIN_DIR"
        echo "[RaySeed FSR Linux] Official repo: https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases"
        echo "[RaySeed FSR Linux] Place libamd_fidelityfx_loader_vk.so or libamd_fidelityfx_upscaler_vk.so in $BIN_DIR"
        echo "[RaySeed FSR Linux] Without it, RaySeed falls back cleanly to built-in TAA."
        ;;
    xess)
        echo "[RaySeed XeSS Linux] Target directory: $BIN_DIR"
        echo "[RaySeed XeSS Linux] Official repo: https://github.com/intel/xess/releases"
        echo "[RaySeed XeSS Linux] Place libxess.so (and optional libxess_fg.so) in $BIN_DIR"
        echo "[RaySeed XeSS Linux] Without it, RaySeed falls back cleanly to built-in TAA."
        ;;
    mfg-unlocker)
        if [[ "$UNINSTALL" -eq 1 ]]; then
            echo "[RaySeed MFG Linux] Removing optional FG libraries from $BIN_DIR..."
            for f in sl.dlss_g.dll nvngx_dlssg.dll libnvidia-ngx-dlssg.so; do
                if [[ -f "$BIN_DIR/$f" ]]; then
                    if [[ "$DRY_RUN" -eq 1 ]]; then
                        echo "  Dry-run: would remove $BIN_DIR/$f"
                    else
                        rm -f "$BIN_DIR/$f"
                        echo "  Removed $f"
                    fi
                fi
            done
            echo "[RaySeed MFG Linux] Cleanup complete."
        else
            echo "[RaySeed MFG Linux] DLSS-G / Multi-Frame Generation is Windows/RTX-only (Streamline swapchain hook)."
            echo "[RaySeed MFG Linux] In Linux --headless mode, Frame Generation is always disabled (fallbackReason=headless)."
        fi
        ;;
    reflex2)
        echo "[RaySeed Reflex 2 Linux] Checking for libnvidia-ngx-latewarp.so in $BIN_DIR..."
        if [[ -f "$BIN_DIR/libnvidia-ngx-latewarp.so" ]]; then
            echo "[RaySeed Reflex 2 Linux] Found $BIN_DIR/libnvidia-ngx-latewarp.so"
        else
            echo "[RaySeed Reflex 2 Linux] Official NGX Latewarp SO not present."
            echo "[RaySeed Reflex 2 Linux] Built-in cross-vendor latewarp.comp (latewarp_shader) is READY."
            echo "[RaySeed Reflex 2 Linux] Run with: --latency latewarp"
        fi
        ;;
    *)
        echo "[RaySeed SDK] Unsupported SDK: $SDK" >&2
        exit 1
        ;;
esac
