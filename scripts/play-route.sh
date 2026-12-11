#!/usr/bin/env bash
# Drive the game through Play Now into live downs, headless, and record a run.
#
#   scripts/play-route.sh [extra probe_mode.py args...]
#
# Route: start1 cadence -> menus -> Team Select (LEFT) -> coin toss -> kickoff,
# then on every play: A presses on the play-call screen (mode 5) pick a formation
# and a play, and A presses while lined up (mode 2) work the kick meter or snap
# the ball. The CPU plays the rest. Runs land in local/runs/ (gitignored).
#
# Mode map (mode manager 0x7BA00): 1 pregame/coin toss, 5 play call, 2 on the
# field before and at the snap/kick, 3 play over, 4 presentation/huddle,
# 6 the end-of-quarter menu (A on its preselected Resume Game), 7 post-game.
#
# The mode-5 and mode-2 scripts count presses over the whole run, not per play:
# for a full game (about 45 minutes headless) lengthen them, e.g. 600 and 1500.
#
# Useful extras: --capture-every 300 (frame every 300 presents),
# --instance N (parallel runs; N >= 2 uses its own hddN), --observe/--timeout.
# --menu-retry keeps pressing on Team Select, which ignores early presses on
# some boots.
#
# PLAY_ROUTE_SCOREBOARD=<python with cactus-compute> also runs
# tools/scoreboard_watch.py: it reads the clock and down from the captures and
# the script exits 1 if the game clock never moves (e.g. delay of game).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${PLAY_ROUTE_OUT:-$ROOT/local/runs/play-route}"
mkdir -p "$OUT"

repeat() { local tok="$1" n="$2" s=""; for _ in $(seq 1 "$n"); do s+="$tok,"; done; printf '%s' "${s%,}"; }
MODE5="$(repeat 'A@1.5' 30)"                 # formation, then play, on each play-call screen
MODE2="A@3,A@1,A@1,$(repeat 'A@1.5' 80)"     # kick meter (3 presses), then snaps

export NCAA_HEADLESS=1 XBE_TIME_SCALE_STAGE2="${XBE_TIME_SCALE_STAGE2:-2.0}" XBE_TRACE_FIELDGATE=1
PROBE=(python3 "$ROOT/tools/probe_mode.py"
    --time-scale 1 --start1 --menu-route --menu-pulses 5 --menu-retry 40 --select-team LEFT
    --phase1-action A --phase1-followup A --mode6-action A
    --mode5-script "$MODE5" --mode2-script "$MODE2"
    --observe 420 --timeout 700 --output-parent "$OUT")
if [[ -z "${PLAY_ROUTE_SCOREBOARD:-}" ]]; then
    exec "${PROBE[@]}" "$@"
fi
"$PLAY_ROUTE_SCOREBOARD" -I "$ROOT/tools/scoreboard_watch.py" "$OUT" --timeout 900 &
WATCH=$!
status=0
"${PROBE[@]}" --capture-every 300 "$@" || status=$?
watch_status=0
wait "$WATCH" || watch_status=$?
exit $(( status ? status : watch_status ))
