#!/usr/bin/env bash
# College Football 2004 recomp (NCAA Football 2004, original Xbox, USA) - native Linux build.
#
# Finds the disc image in assets/, extracts default.xbe when needed, writes
# config/game.toml with the host-tools xbe_symbols on first run, configures the
# game with the fetched Vulkan headers when the host has none, and builds.
set -euo pipefail

PRESET="${1:-linux-release}"
cd "$(dirname "$0")"
ROOT="$PWD"

GAME_XBE="default.xbe"
GAME_EXE="NCAA2004"
OUT="$ROOT/out/build/$PRESET"
HOST_OUT="$ROOT/out/build/host-tools"

say() { printf '%s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }

say
say "  NCAA Football 2004 - build (${PRESET})"
say "  ================================================"
say

# ---- tools ----------------------------------------------------------------
say "[1/4] Toolchain"
MISSING=()
for tool in clang clang++ cmake ninja; do
    command -v "$tool" >/dev/null 2>&1 || MISSING+=("$tool")
done
if [ "${#MISSING[@]}" -ne 0 ]; then
    die "missing: ${MISSING[*]}. Install clang, cmake and ninja, then run this again."
fi
clang++ --version | head -n 1

[ -f "$ROOT/sdk/cmake/XbeRecomp.cmake" ] || \
    die "the SDK is missing at sdk/. Run: git submodule update --init"
[ -f "$ROOT/sdk/xdk/5455/layout.toml" ] || \
    die "sdk/xdk/5455/layout.toml is missing; see docs/xdk-5455.md."

# ---- game image -----------------------------------------------------------
say "[2/4] Game files"
if [ ! -f "$ROOT/assets/$GAME_XBE" ]; then
    ISO=""
    shopt -s nullglob
    for candidate in "$ROOT"/assets/*.iso "$ROOT"/assets/*.ISO; do
        ISO="$candidate"
        break
    done
    shopt -u nullglob

    if [ -z "$ISO" ]; then
        say "  Put the game in assets/ first:"
        say "    $ROOT/assets"
        say "  Either a disc image (.iso), or $GAME_XBE with the extracted game files beside it."
        exit 1
    fi

    command -v python3 >/dev/null 2>&1 || \
        die "python3 is required to extract $GAME_XBE from $ISO"
    say "  extracting $GAME_XBE from $ISO"
    python3 "$ROOT/tools/xiso_extract.py" extract "$ISO" "$ROOT/assets" --only "$GAME_XBE"
fi
[ -f "$ROOT/assets/$GAME_XBE" ] || die "assets/$GAME_XBE is still missing after extraction."

# ---- config ---------------------------------------------------------------
say "[3/4] XDK symbols"
if [ -f "$ROOT/config/game.toml" ]; then
    say "      config/game.toml already present; not overwriting it"
else
    [ -f "$ROOT/sdk/xdk/5455/signatures.toml" ] || \
        die "sdk/xdk/5455/signatures.toml is missing; see docs/xdk-5455.md."

    say "      building host tools"
    cmake --preset host-tools >/dev/null
    cmake --build --preset host-tools --target xbe_symbols >/dev/null

    TMP_CONFIG="config/.game.toml.$$"
    trap 'rm -f "$ROOT/$TMP_CONFIG"' EXIT
    say "      generating config/game.toml"
    if ! "$HOST_OUT/xbe_symbols" "assets/$GAME_XBE" sdk/xdk --out "$TMP_CONFIG"; then
        die "xbe_symbols could not write config/game.toml (is the 5455 signature set usable?)"
    fi
    [ -s "$TMP_CONFIG" ] || die "xbe_symbols wrote an empty config/game.toml"
    mv "$TMP_CONFIG" "$ROOT/config/game.toml"
    trap - EXIT
fi

# ---- game ----------------------------------------------------------------
say "[4/4] Game code"
CMAKE_ARGS=()
CACHE="$OUT/CMakeCache.txt"
if [ -d "$ROOT/vendor/vulkan-headers/include" ] && \
   ! { [ -f "$CACHE" ] && grep -q '^Vulkan_INCLUDE_DIR:' "$CACHE"; }; then
    CMAKE_ARGS+=("-DVulkan_INCLUDE_DIR=$ROOT/vendor/vulkan-headers/include")
    say "      using vendored Vulkan headers"
fi

cmake --preset "$PRESET" "${CMAKE_ARGS[@]}"
say "      first build recompiles the image; expect a long build"
cmake --build --preset "$PRESET"

say
say "  Built."
say "  $OUT/$GAME_EXE"
say
