#!/usr/bin/env bash
set -euo pipefail
if [[ "${1:-}" == "--help" || "${1:-}" == "-h" ]]; then
    echo "Usage: install_deps_ubuntu.sh"
    echo "Installs Ubuntu/Debian build, Vulkan, Lavapipe, validation, and shader packages for RaySeed."
    exit 0
fi
sudo apt-get update
sudo apt-get install -y \
    build-essential cmake git python3 curl \
    glslang-tools spirv-tools \
    libvulkan-dev vulkan-validationlayers mesa-vulkan-drivers \
    shellcheck
echo "[RaySeed] Ubuntu dependencies installed."
