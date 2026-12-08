#!/usr/bin/env bash
# First-time development setup. Safe to rerun.
#   - checks out the SDK submodule (sdk/)
#   - fetches Vulkan-Headers into vendor/ when the host has no vulkan-headers package
#   - creates the gitignored local/ and assets/ folders
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

VULKAN_URL="https://github.com/KhronosGroup/Vulkan-Headers.git"
VULKAN_TAG="v1.4.357"

say() { printf '%s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }
command -v git >/dev/null 2>&1 || die "git is required"

say "Development setup"
say "================="

say "  SDK submodule"
git submodule update --init --recursive

if [ -f /usr/include/vulkan/vulkan_core.h ]; then
    say "  system Vulkan headers found"
elif [ -f vendor/vulkan-headers/include/vulkan/vulkan_core.h ]; then
    say "  Vulkan headers already fetched"
else
    say "  fetching Vulkan-Headers $VULKAN_TAG"
    rm -rf vendor/vulkan-headers-src
    git clone -q --branch "$VULKAN_TAG" --depth 1 "$VULKAN_URL" vendor/vulkan-headers-src
    mkdir -p vendor/vulkan-headers
    cp -a vendor/vulkan-headers-src/include vendor/vulkan-headers/include
fi

mkdir -p assets local
say
say "Done. Put your own disc image (.iso) in assets/ and run ./build.sh."
