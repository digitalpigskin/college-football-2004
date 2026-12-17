#!/usr/bin/env bash
# Regression run: a scripted Play Now game, headless, then a pass/fail health check.
#
#   scripts/regress.sh [minutes] [extra probe_mode.py args...]
#
# Plays Play Now through scripts/play-route.sh for about <minutes> (default 12) of wall time
# with the commentary-read and pacing traces on (and without the probe's gate-flash capture,
# which stalls a frame per play), captures a frame every 600 presents, then runs
# tools/run_check.py on the run: no crash or device loss, plays keep coming, sounds and
# commentary keep starting, no blank frames. Exit status 0 only if every check passes.
# A screen that waits for a button after a play (the penalty accept/decline) gets A after 20 game
# seconds in mode 4 (--mode4-unstick, #140).
# The run and its check (check.json) land in local/runs/regress/ (gitignored); captures are
# game screenshots and stay there.
#
# Don't start it while someone is playing on the same machine: it competes for the CPU and GPU.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MIN="${1:-12}"
[[ $# -gt 0 ]] && shift
[[ "$MIN" =~ ^[0-9]+$ ]] || { echo "usage: $0 [minutes] [probe_mode args...]" >&2; exit 2; }
# probe_mode counts --observe in game seconds; play-route runs the game at XBE_TIME_SCALE_STAGE2
# (default 2), so scale it to get <minutes> of wall time.
SCALE="${XBE_TIME_SCALE_STAGE2:-2.0}"
OBS=$(awk -v m="$MIN" -v s="$SCALE" 'BEGIN { printf "%d", m * 60 * s }')
OUT="$ROOT/local/runs/regress"
mkdir -p "$OUT"

# A long game needs enough scripted presses: about one play a minute at game speed 2.
repeat() { local tok="$1" n="$2" s=""; for _ in $(seq 1 "$n"); do s+="$tok,"; done; printf '%s' "${s%,}"; }
PLAYS=$(( MIN * 4 + 20 ))
M5="$(repeat 'A@1.5' $(( PLAYS * 2 )))"
M2="A@3,A@1,A@1,$(repeat 'A@1.5' $(( PLAYS * 5 )))"

count_runs() { local n=0 d; for d in "$OUT"/ncaa_mode_*/; do [[ -d "$d" ]] && n=$((n + 1)); done; echo "$n"; }
before=$(count_runs)
status=0
PLAY_ROUTE_OUT="$OUT" XBE_TRACE_FILEIO_MATCH=spchdata XBE_VK_TRACE_PACING=1 XBE_TRACE_DSOUND=1 \
    "$ROOT/scripts/play-route.sh" --mode5-script "$M5" --mode2-script "$M2" \
    --observe "$OBS" --timeout $(( OBS + 600 )) --capture-every 600 --no-gate-capture --mode4-unstick 20 "$@" || status=$?
run=$(ls -dt "$OUT"/ncaa_mode_*/ 2>/dev/null | head -1 || true)
run="${run%/}"
if [[ -z "$run" || $(count_runs) -le $before ]]; then
    echo "regress: no run directory was created (play-route exit $status)" >&2
    exit 1
fi
echo "regress: run $run (play-route exit $status)"
PY="${REGRESS_PYTHON:-python3}"   # the frame check needs numpy and Pillow
"$PY" "$ROOT/tools/run_check.py" "$run" --json "$run/check.json"
