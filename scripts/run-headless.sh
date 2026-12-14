#!/usr/bin/env bash
# Run the built game without taking over the desktop.
#
#   scripts/run-headless.sh [seconds] [width] [height]
#
# Uses gamescope's headless backend at 640x480 by default. Set NCAA_AUTOSTART=1
# to exercise the scripted Start/A pad, XBE_VK_DEBUG_DRAW=1 for a draw dump on
# every 60th present, and XBE_CAPTURE_DIR + XBE_VK_CAPTURE_EVERY=N to write
# front_NNNNN.bmp frames. The process is killed after `seconds` (default 20).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SECONDS_TO_RUN="${1:-20}"
W="${2:-640}"
H="${3:-480}"
REFRESH="${NCAA_REFRESH:-60}"
EXE="$ROOT/out/build/linux-release/NCAA2004"

[ -x "$EXE" ] || { echo "error: $EXE is not built; run ./build.sh first" >&2; exit 1; }

cd "$(dirname "$EXE")"
if [ -n "${NCAA_HEADLESS:-}" ]; then
    # NCAA_HEADLESS=1: no gamescope/swapchain; the backend presents offscreen
    # and the frame loop free-runs (used with XBE_TIME_SCALE for fast cycles).
    exec timeout "${SECONDS_TO_RUN}s" env SDL_VIDEODRIVER=dummy \
        SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-dummy}" ./NCAA2004 ${NCAA_INSTANCE:+--instance "$NCAA_INSTANCE"}
fi
command -v gamescope >/dev/null 2>&1 || { echo "error: gamescope is required for the headless run" >&2; exit 1; }
exec timeout "${SECONDS_TO_RUN}s" gamescope \
    --backend headless -W "$W" -H "$H" -w "$W" -h "$H" -r "$REFRESH" -- \
    env XBE_NO_LAUNCHER=1 SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-dummy}" ./NCAA2004 ${NCAA_INSTANCE:+--instance "$NCAA_INSTANCE"}
