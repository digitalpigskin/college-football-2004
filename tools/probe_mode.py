#!/usr/bin/env python3
"""Run the observed Play Now route with log-only mode-manager tracing.

The repeated post-wait A pulses reproduce a previously observed route; they are
not a guaranteed tick-synchronized controller. The game and its pad file are
isolated under a new temporary directory, and only this process group is stopped.
"""
import argparse
import json
import os
import pathlib
import re
import signal
import subprocess
import sys
import tempfile
import hashlib
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
# Windows: build.ps1's release preset, the exe started directly (no bash, no gamescope);
# elsewhere: build.sh's linux-release, started through scripts/run-headless.sh.
WINDOWS = os.name == "nt"
BUILD = ROOT / ("out/build/release" if WINDOWS else "out/build/linux-release")
BINARY = BUILD / ("NCAA2004.exe" if WINDOWS else "NCAA2004")


def launch(seconds, env, output):
    if not WINDOWS:
        return subprocess.Popen([str(ROOT / "scripts/run-headless.sh"), str(seconds)],
                                cwd=ROOT, env=env, stdin=subprocess.DEVNULL,
                                stdout=output, stderr=subprocess.STDOUT, start_new_session=True)
    # as run-headless.sh: NCAA_HEADLESS=1 runs without a window (SDL's dummy video driver);
    # the driver's own timeout stops the game, run-headless.sh's `timeout` has no part here
    env = dict(env)
    if env.get("NCAA_HEADLESS"):
        env.setdefault("SDL_VIDEODRIVER", "dummy")
        env.setdefault("SDL_AUDIODRIVER", "dummy")
    argv = [str(BINARY)]
    if env.get("NCAA_INSTANCE"):
        argv += ["--instance", env["NCAA_INSTANCE"]]
    return subprocess.Popen(argv, cwd=BUILD, env=env, stdin=subprocess.DEVNULL, stdout=output,
                            stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NEW_PROCESS_GROUP)


def stop(proc, hard):
    if WINDOWS:
        (proc.kill if hard else proc.terminate)()
    else:
        os.killpg(proc.pid, signal.SIGKILL if hard else signal.SIGTERM)


def _sha256(path):
    try:
        h = hashlib.sha256()
        with open(path, "rb") as f:
            for b in iter(lambda: f.read(1 << 20), b""):
                h.update(b)
        return h.hexdigest()
    except OSError:
        return None

ALLOWED_XBE_ENV = frozenset({
    'XBE_DSOUND_DUMP_VOICES', 'XBE_LAUNCHER_KEYS', 'XBE_LAUNCHER_PICK', 'XBE_LAUNCHER_SHOT', 'XBE_NO_LAUNCHER', 'XBE_TRACE_FIELD_MESH', 'XBE_TRACE_UI_IMAGES', 'XBE_VK_CAPTURE_FROM', 'XBE_MSAA_AB', 'XBE_MSAA_FORCE_DEPTH',
    'XBE_ALLOW_HIGH_CONTIG', 'XBE_ALLOW_PTRACE', 'XBE_ARM_A_TEAM', 'XBE_CAPTURE_DIR', 'XBE_FULL_WIDTH', 'XBE_CAPTURE_PROBE', 'XBE_CS_SPIN', 'XBE_D3D12_DEBUG', 'XBE_D3D12_TRACE_GPU_TIME', 'XBE_VIS_ASYNC',
    'XBE_DEBUG_VS', 'XBE_VK_REVERSED_Z', 'XBE_DIAG_MAGENTA', 'XBE_DSOUND_DUMP', 'XBE_DUMP_RAM_PATH', 'XBE_DUMP_RAM_PRESENT', 'XBE_DUMP_TEX_ADDR', 'XBE_DUMP_TEX_ALPHA', 'XBE_DUMP_TEX_LIMIT',
    'XBE_DUMP_TEX_SIZE', 'XBE_DXC_INCLUDE', 'XBE_FAST_UNTIL', 'XBE_FONT_ALPHA', 'XBE_FONT_ATEST', 'XBE_FONT_IDENTITY',
    'XBE_FONT_NO_DEPTH', 'XBE_FONT_SCREEN', 'XBE_FONT_SCREEN_LOCAL', 'XBE_FONT_SCREEN_OFFSET', 'XBE_FONT_SYNC_TRANSFORMS', 'XBE_FONT_WHITE',
    'XBE_FONT_WORLD', 'XBE_FONT_Z0', 'XBE_FONT_ZALWAYS', 'XBE_FORCE_', 'XBE_GLSLANG', 'XBE_GLSLANG_INCLUDE', 'XBE_GLSLANG_RES', 'XBE_HASH',
    'XBE_HAVE_DXC', 'XBE_HAVE_DXC_FOUND', 'XBE_HAVE_GLSLANG_FOUND', 'XBE_HOST_SOURCES', 'XBE_HOST_TOOLS_DIR',
    'XBE_IMGUI_SOURCES', 'XBE_LLD_LINK', 'XBE_MUTE', 'XBE_NO_CALLBACK_ABI', 'XBE_NO_CS_SPIN', 'XBE_NO_DEPTH_3D',
    'XBE_NO_QUAD', 'XBE_NO_STATE_DIRTY', 'XBE_NO_TARGETED_WAKE', 'XBE_NO_UI_ZWRITE', 'XBE_NO_UVRECT', 'XBE_PERF',
    'XBE_PRESERVE_ABI', 'XBE_PROBE_AT', 'XBE_PROBE_EVERY', 'XBE_PROBE_READS', 'XBE_RAW_VERTICES', 'XBE_RECOMP_HOST',
    'XBE_RECOMP_SOURCES', 'XBE_RENDERER', 'XBE_RENDER_THREAD', 'XBE_RUNTIME_SOURCES', 'XBE_RUN_ID', 'XBE_SDK_DIR', 'XBE_SDK_DIR_NATIVE',
    'XBE_RNG_SEED', 'XBE_WEATHER', 'XBE_SHADER_BACKEND', 'XBE_SHADER_DEFINES', 'XBE_SHADER_INCLUDES', 'XBE_SHADER_LIBS', 'XBE_SKIP_UI_PANEL', 'XBE_SKIP_UI_SPRITES',
    'XBE_SPIRV', 'XBE_SPIRV_DXC', 'XBE_SPIRV_GLSLANG', 'XBE_STATE_VERIFY', 'XBE_TIME_SCALE', 'XBE_TIME_SCALE_STAGE2',
    'XBE_TRACE_AUDIO', 'XBE_TRACE_DSOUND', 'XBE_TRACE_PAD',
    'XBE_TRACE_B40', 'XBE_TRACE_BINK', 'XBE_TRACE_CPUSTART', 'XBE_TRACE_DISPATCH', 'XBE_TRACE_DRAW_EMITTER', 'XBE_TRACE_DSOUND_MIX',
    'XBE_TRACE_DS_CURSOR', 'XBE_TRACE_ENGINE', 'XBE_TRACE_FIELDGATE', 'XBE_TRACE_FIELD_ALPHA', 'XBE_TRACE_FIELD_TEX', 'XBE_TRACE_FILEIO', 'XBE_TRACE_FILEIO_MATCH', 'XBE_TRACE_DSOUND_VOICES',
    'XBE_TRACE_FLAG', 'XBE_TRACE_FLAGBITS', 'XBE_TRACE_FLAGSET', 'XBE_TRACE_FOCUS', 'XBE_TRACE_FONT', 'XBE_TRACE_FONT_DRAW',
    'XBE_TRACE_FONT_PALETTE', 'XBE_TRACE_FONT_UV', 'XBE_TRACE_GAMEEVENT', 'XBE_TRACE_MAP', 'XBE_TRACE_MEM', 'XBE_TRACE_MENUTICK',
    'XBE_TRACE_MESHDUMP', 'XBE_TRACE_MESHLIST', 'XBE_TRACE_MESH_CALLER', 'XBE_TRACE_PUSHREC', 'XBE_PUSHREC_HOST', 'XBE_CAPTURE_ON_PLAY', 'XBE_TRACE_TIMELINE', 'XBE_TRACE_MODE', 'XBE_TRACE_MODELS', 'XBE_TRACE_PADSTALE', 'XBE_TRACE_PADWIN',
    'XBE_TRACE_PHASE1', 'XBE_TRACE_PLAYCTL', 'XBE_TRACE_QUEUE', 'XBE_TRACE_READY', 'XBE_TRACE_REGS', 'XBE_TRACE_SCENE',
    'XBE_TEST_PADS', 'XBE_TEST_PADS_CMD', 'XBE_TEST_PADS_RAW', 'XBE_TEST_PADS_SCRIPT', 'XBE_TRACE_BALLSNAP', 'XBE_TRACE_SNAP', 'XBE_TRACE_STALL', 'XBE_TRACE_START', 'XBE_TRACE_START2', 'XBE_TRACE_STARTGAME', 'XBE_TRACE_STATE',
    'XBE_TRACE_SUBMIT', 'XBE_TRACE_TEAMCOMMIT', 'XBE_TRACE_TEAMSEL', 'XBE_TRACE_TRANSFORM', 'XBE_TRACE_UIMATRIX', 'XBE_TRACE_UISTUDIO',
    'XBE_TRACE_UIS_CMD', 'XBE_TRACE_UIS_RATE_EVAL', 'XBE_TRACE_UIS_REC0', 'XBE_TRACE_UIS_RELOC', 'XBE_TRACE_UI_EVENTS', 'XBE_TRACE_UI_FRAME',
    'XBE_TRACE_UI_ORDER', 'XBE_TRACE_UI_PANELS', 'XBE_TRACE_UI_PANELS_FROM', 'XBE_TRACE_UI_QUADS', 'XBE_TRACE_UI_TEXT', 'XBE_TRACE_UI_VERTS',
    'XBE_TRACE_VISFLUSH', 'XBE_TRACE_VISIBILITY', 'XBE_TRACE_VISLIST', 'XBE_TRACE_VISLIST_DUMP', 'XBE_TRACE_VIS_LAYOUT', 'XBE_TRACE_VSC78',
    'XBE_TRACE_VSCKEY', 'XBE_TRACE_VSC_FROM', 'XBE_UV_TEXEL_SCALE', 'XBE_VIS_DROP',
    'XBE_VIS_FORCE', 'XBE_VIS_LEGACY', 'XBE_VIS_OLD', 'XBE_VK_CAPTURE_EVERY', 'XBE_VK_DEBUG', 'XBE_VK_DEBUG_DRAW',
    'XBE_VK_DEBUG_PRESENT', 'XBE_VK_DEBUG_TEX', 'XBE_VK_DRAW_BBOX', 'XBE_VK_DUMP_TEX', 'XBE_VK_GATE_CAPTURE', 'XBE_VK_GATE_FLASH',
    'XBE_VK_IMGUI', 'XBE_VK_IMGUI_SDL3', 'XBE_VK_SHOT_TARGETS', 'XBE_VK_STEP_DETAIL_DRAWS', 'XBE_VK_STEP_DRAWS', 'XBE_VK_STEP_PRESENT',
    'XBE_VK_STEP_TRIGGER', 'XBE_VK_TRACE_DRAW_COUNT', 'XBE_VK_TRACE_DRAW_MINVERTS', 'XBE_VK_TRACE_MIN_PRESENT', 'XBE_VK_TRACE_PACING', 'XBE_VK_TRACE_GPU_TIME', 'XBE_PROF_TITLE', 'XBE_VK_TRACE_PSO_STRIDES',
    'XBE_NO_SURFACE_CACHE', 'XBE_TRACE_SURFACE_CACHE', 'XBE_VK_GATE_DELAY', 'XBE_DUMP_RAM_ON_STEP', 'XBE_VK_DUMP_FIELD_VERTS', 'XBE_VK_STEP_ON_COUNT', 'XBE_VK_ZBIAS_INDEXED', 'XBE_VK_ZLESS_AS_LEQUAL', 'XBE_VK_DUMP_POS_COUNTS', 'NCAA_TRACE_XAPIINIT',
})


RETAIL_TEAMS = (70, 51)
RETAIL_CONTROLLERS = (0x00, 0xFF)


def scene_gate(teams, controller_bytes):
    reasons = []
    team_ok = tuple(teams or ()) == RETAIL_TEAMS
    if not team_ok:
        reasons.append("teams=%s (need %u/%u)" % (
            "unknown" if not teams else "%u/%u" % tuple(teams),
            RETAIL_TEAMS[0], RETAIL_TEAMS[1]))
    controller_ok = tuple(controller_bytes or ()) == RETAIL_CONTROLLERS
    if not controller_ok:
        reasons.append("controller_bytes=%s (need %02X/%02X)" % (
            "unknown" if controller_bytes is None else "%02X/%02X" % tuple(controller_bytes),
            RETAIL_CONTROLLERS[0], RETAIL_CONTROLLERS[1]))
    return {
        "scene_gate_ok": not reasons,
        "scene_gate_refusal": None if not reasons else "; ".join(reasons),
    }


def scan_scene_gate(log_text):
    teams = None
    controllers = None
    for line in log_text.splitlines():
        if "RENDER 9AB70 " in line:
            match = re.search(r"\bteams=(\d+)/(\d+)", line)
            if match:
                teams = (int(match.group(1)), int(match.group(2)))
        elif "P1 INIT150960 enter " in line:
            match = re.search(r"\bc6=([0-9A-Fa-f]{2})/([0-9A-Fa-f]{2})", line)
            if match:
                controllers = (int(match.group(1), 16), int(match.group(2), 16))
    return scene_gate(teams, controllers)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--time-scale", type=float, default=1.0,
                    help="virtual clock speed: all probe waits/holds/action spacings are divided by this "
                         "(must match XBE_TIME_SCALE in the game run)")
    ap.add_argument("--observe", type=float, default=20,
                    help="seconds to observe after the driver finishes or engine entry")
    ap.add_argument("--timeout", type=int, default=130,
                    help="maximum headless game lifetime in seconds")
    ap.add_argument("--post-start-wait", type=float, default=32)
    ap.add_argument("--pulses", type=int, default=16,
                    help="A pulses after the wait (0 allowed when scripting)")
    ap.add_argument("--start1-button", default="START", choices=("START", "A"),
                    help="stage-one button for the start1 cadence")
    ap.add_argument("--start1", action="store_true",
                    help="use the start1 cadence: 4 A onsets 2.5 s apart, START 4.2 s after the last release")
    ap.add_argument("--commit-wait", type=float, default=2,
                    help="seconds to wait after Controller Select before START")
    ap.add_argument("--engine-wait", type=float, default=15,
                    help="maximum seconds to wait for engine entry after the ready event")
    ap.add_argument("--no-gate-capture", action="store_true",
                    help="leave XBE_VK_GATE_CAPTURE unset: its capture logs every draw of the gate present "
                         "(tens of thousands of lines), a stall of up to a second per play that spoils pacing runs")
    ap.add_argument("--gate-capture", type=int,
                    help="capture the Nth field-gate flash (runtime hook writes the trigger)")
    ap.add_argument("--capture-every", type=int, default=0,
                    help="capture a frame every N presents; 0 disables captures")
    ap.add_argument("--vk-step-mode", type=int,
                    help="capture draw prefixes after entering this mode")
    ap.add_argument("--vk-step-count", type=int, default=1, help="number of step captures during the mode")
    ap.add_argument("--vk-step-interval", type=float, default=1.0, help="seconds between repeated step captures")
    ap.add_argument("--vk-step-delay", type=float, default=1,
                    help="seconds to remain in the target mode before capture")
    ap.add_argument("--vk-step-draws", default="0,1,2,3,10,32,64,128,256,512,750,850",
                    help="zero-based draw indices to capture before")
    ap.add_argument("--output-parent", type=pathlib.Path,
                    help="existing directory for the isolated run (default: system temporary directory)")
    ap.add_argument("--instance", type=int, default=0,
                    help="recomp app instance (--instance N); N >= 2 uses the per-instance hddN save")
    ap.add_argument("--hdd-template", type=pathlib.Path,
                    help="pinned hdd/profile template copied into the instance hdd before launch")
    ap.add_argument("--phase1-action", choices=("A", "START"),
                    help="send one normal button pulse after mode 1 enters phase 1")
    ap.add_argument("--phase1-delay", type=float, default=3,
                    help="seconds to wait after phase-1 entry before the optional pulse")
    ap.add_argument("--phase1-followup", choices=("A", "START"),
                    help="send a second normal pulse after the phase-1 action")
    ap.add_argument("--phase1-followup-delay", type=float, default=4,
                    help="seconds between the phase-1 pulse and its follow-up")
    ap.add_argument("--state5-action", choices=("A", "START"),
                    help="send one normal pulse if the phase-1 poll reaches state 5")
    ap.add_argument("--state5-delay", type=float, default=4,
                    help="seconds to wait after state 5 before the optional pulse")
    ap.add_argument("--mode5-action", choices=("A", "START"),
                    help="send one normal pulse after mode 5 entry")
    ap.add_argument("--mode2-action", choices=["A","B","X","Y","BLACK","WHITE","START"],
                    help="button to send during mode 2")
    ap.add_argument("--mode2-script",
                    help="comma-separated mode-2 tokens sent in order (overrides --mode2-action)")
    ap.add_argument("--mode2-actions", type=int, default=1, help="mode-2 action repeats (1-40)")
    ap.add_argument("--mode2-interval", type=float, default=1.5, help="seconds between mode-2 actions")
    ap.add_argument("--mode3-action", choices=["A","B","X","Y","BLACK","WHITE","START"],
                    help="button to send during mode 3")
    ap.add_argument("--mode3-actions", type=int, default=1, help="mode-3 action repeats (1-40)")
    ap.add_argument("--mode3-interval", type=float, default=1.5, help="seconds between mode-3 actions")
    ap.add_argument("--mode3-delay", type=float, default=1.0, help="seconds after mode-3 entry before acting")
    ap.add_argument("--mode4-action", choices=["A","B","X","Y","BLACK","WHITE","START","LSDOWN","LSUP","LSLEFT","LSRIGHT"],
                    help="button or stick direction to send during mode 4")
    ap.add_argument("--mode4-actions", type=int, default=1, help="mode-4 action repeats (1-40)")
    ap.add_argument("--mode4-script", help="comma-separated mode-4 tokens sent in order (overrides --mode4-action)")
    ap.add_argument("--mode4-hold", type=float, default=0.5,
                    help="seconds each mode-4 token is held (a held direction auto-repeats in the game's menus, so "
                         "menu steps want a short hold, such as 0.15)")
    ap.add_argument("--mode4-interval", type=float, default=1.0, help="seconds between mode-4 actions")
    ap.add_argument("--mode4-delay", type=float, default=1.0, help="seconds after mode-4 entry before acting")
    ap.add_argument("--mode4-unstick", type=float, default=0.0,
                    help="seconds in one mode-4 stay before pressing A every 3 s (0: off); answers screens "
                         "that wait for a button, such as the penalty accept/decline")
    ap.add_argument("--mode6-action", choices=("A", "START"),
                    help="press this every --mode6-interval seconds while in mode 6 (the half-time menu)")
    ap.add_argument("--mode6-interval", type=float, default=3.0, help="seconds between mode-6 presses")
    ap.add_argument("--mode5-script",
                    help="comma-separated mode-5 tokens sent in order after --mode5-delay (overrides --mode5-action)")
    ap.add_argument("--mode5-interval", type=float, default=1.0,
                    help="seconds between mode-5 script tokens")
    ap.add_argument("--mode5-delay", type=float, default=5,
                    help="seconds to wait after mode 5 before the optional pulse")
    ap.add_argument("--mode5-actions", type=int, default=1,
                    help="maximum pulses, one per distinct mode-5 entry (1-10)")
    ap.add_argument("--kick", action="store_true",
                    help="on mode 2, send the documented three A presses for the kick meter")
    ap.add_argument("--kick-delay", type=float, default=6,
                    help="seconds after mode-2 entry before the first kick pulse")
    ap.add_argument("--kick-interval", type=float, default=1.5,
                    help="seconds between kick pulse starts")
    ap.add_argument("--menu-route", action="store_true",
                    help="after Team Select appears, try A, then START on Controller Select")
    ap.add_argument("--pre-start-down", type=int, default=0,
                    help="DOWN presses on the main menu before START")
    ap.add_argument("--menu-script", default="",
                    help="comma-separated menu keys D/U/A/S sent before the A pulses")
    ap.add_argument("--menu-down", type=int, default=0,
                    help="DOWN presses on the main menu before the A pulses")
    ap.add_argument("--team-script",
                    help="tokens sent on Team Select before the advance pulses (e.g. X or X,A); with --start1, "
                         "BUTTON@GAP>SIDE:TEAM repeats a short press until Team Select shows TEAM (docs/testing.md)")
    ap.add_argument("--menu-pulses", type=int, default=6,
                    help="maximum A pulses to try on Team Select (1-40)")
    ap.add_argument("--menu-start-pulses", type=int, default=3,
                    help="START pulses to try on Team Select if A pulses do not reach Controller Select (0-10)")
    ap.add_argument("--menu-retry", type=float, default=0,
                    help="after the A and START pulses, keep alternating them on Team Select for up to this many seconds")
    ap.add_argument("--practice-script",
                    help="comma-separated tokens sent after the practice entry (WHITE@0.5 style delays)")
    ap.add_argument("--practice-y-delay", type=float, default=0.0,
                    help="seconds after the practice entry before sending Y")
    ap.add_argument("--practice-y", action="store_true",
                    help="send Y as soon as the 8000001C practice-setup entry tuple appears")
    ap.add_argument("--stadium", action="store_true",
                    help="on Controller Select, press Y (Select Stadium), then START")
    ap.add_argument("--select-team", choices=("LEFT", "RIGHT", "UP", "DOWN", "LSLEFT", "LSRIGHT", "A"),
                    help="on Controller Select, try this direction (or A alone) and A before START")
    args = ap.parse_args()
    TS = args.time_scale if args.time_scale > 0 else 1.0
    if (args.observe < 0 or args.timeout <= 0 or args.commit_wait < 0 or args.post_start_wait < 0 or args.engine_wait < 0 or
            args.pulses < 0 or args.menu_down < 0 or args.menu_down > 20 or
        args.pre_start_down < 0 or args.pre_start_down > 20 or
        args.capture_every < 0 or args.phase1_delay < 0 or
            args.phase1_followup_delay < 0 or args.state5_delay < 0 or args.mode5_delay < 0 or
            args.vk_step_delay < 0 or args.kick_delay < 0 or args.kick_interval < 0.6):
        ap.error("delays, observe and capture-every must be nonnegative; timeout and pulses must be positive")
    if args.vk_step_mode is not None and (args.vk_step_mode < 0 or not re.fullmatch(r"\d+(,\d+)*", args.vk_step_draws)):
        ap.error("--vk-step-mode must be nonnegative and --vk-step-draws must be comma-separated draw indices")
    if args.phase1_followup and not args.phase1_action:
        ap.error("--phase1-followup requires --phase1-action")
    if args.select_team and not args.menu_route:
        ap.error("--select-team requires --menu-route")
    if not 1 <= args.mode5_actions <= 10:
        ap.error("--mode5-actions must be between 1 and 10")
    if args.mode5_actions != 1 and not args.mode5_action:
        ap.error("--mode5-actions requires --mode5-action")
    if not 1 <= args.menu_pulses <= 40:
        ap.error("--menu-pulses must be between 1 and 40")

    if args.output_parent:
        pathlib.Path(args.output_parent).mkdir(parents=True, exist_ok=True)
    directory = pathlib.Path(tempfile.mkdtemp(prefix="ncaa_mode_", dir=args.output_parent))
    pad, log = directory / "pad", directory / "game.log"

    pad_seq = [0]

    def set_pad(token):
        pad_seq[0] += 1
        tmp = directory / "pad.new"
        tmp.write_text(f"{pad_seq[0]} {token}\n")
        # Windows refuses to replace a file another process has open, and the game opens the pad
        # file every 50 ms (NCAA_STEP). It holds it only for one read, so retry briefly.
        for attempt in range(50):
            try:
                os.replace(tmp, pad)
                break
            except PermissionError:
                if not WINDOWS or attempt == 49:
                    raise
                time.sleep(0.005)
        print(f"{time.monotonic() - started:7.2f}s pad seq={pad_seq[0]} {token}", flush=True)

    env = os.environ.copy()
    unknown_xbe = sorted(k for k in env if k.startswith("XBE_") and k not in ALLOWED_XBE_ENV)
    if unknown_xbe:
        ap.error("unrecognized XBE environment variable(s): " + ", ".join(unknown_xbe))
    # The probe must observe a natural route even if the shell still has an old
    # XBE_FORCE_* switch set (the force paths were removed 2026-12-11).
    for key in list(env):
        if key.startswith("XBE_FORCE_") or key in {
            "XBE_NO_CALLBACK_ABI", "XBE_ALLOW_HIGH_CONTIG",
            "XBE_CAPTURE_DIR", "XBE_VK_CAPTURE_EVERY",
        }:
            env.pop(key)
    if args.instance:
        env["NCAA_INSTANCE"] = str(args.instance)
    env.update(NCAA_STEP=str(pad), XBE_TRACE_UI_EVENTS="1", XBE_TRACE_MODE="1",
               XBE_TRACE_ENGINE="1", XBE_TRACE_FLAG="1", XBE_TRACE_STATE="1")
    frames = directory / "frames"
    frames.mkdir(exist_ok=True)
    env["XBE_CAPTURE_DIR"] = str(frames)
    env["XBE_TRACE_FIELDGATE"] = "1"
    if not args.no_gate_capture:
        env["XBE_VK_GATE_CAPTURE"] = "1"
    if args.capture_every:
        env["XBE_VK_CAPTURE_EVERY"] = str(args.capture_every)
    if args.gate_capture is not None:
        env["XBE_VK_GATE_FLASH"] = str(args.gate_capture)
        env["XBE_VK_STEP_TRIGGER"] = str(directory / "vk-step-trigger")
    if args.vk_step_mode is not None:
        trigger = directory / "vk-step-trigger"
        env.update(XBE_VK_STEP_TRIGGER=str(trigger), XBE_VK_STEP_DRAWS=args.vk_step_draws)
    result = {"argv": sys.argv,
              "env": {k: v for k, v in os.environ.items()
                      if k.startswith(("XBE_", "NCAA_")) or k in ("XDG_DATA_HOME", "XDG_RUNTIME_DIR", "WAYLAND_DISPLAY")},
              "binary_sha256": _sha256(BINARY),
              "directory": str(directory), "engine_entry": False, "engine_leave": False,
               "ready_event": False, "screen21": False, "guest_fault": False,
               "mode_lines": 0, "flag_line": None, "state_line": None,
               "phase1": False, "phase1_action_sent": False, "phase1_followup_sent": False,
               "phase1_state5": False, "state5_action_sent": False, "mode5": False,
                "mode5_action_sent": False, "mode5_action_count": 0, "mode2_action_sent": False, "mode3_action_sent": False, "mode4_action_sent": False,
                "mode5_entries": 0, "current_mode": None, "stopped_by_driver": False,
                "mode2_entries": 0, "kick_pulses_sent": 0,
               "driver_error": None,
               "team_select": False, "controller_select": False, "playcall": False, "practice_setup": False, "practice_entry": False,
               "vk_step_requested": False}
    started = time.monotonic()
    if args.instance and args.hdd_template:
        import shutil
        base = BUILD
        target = base / (f"hdd{args.instance}" if args.instance > 1 else "hdd")
        if target.exists():
            shutil.rmtree(target)
        shutil.copytree(args.hdd_template, target)
        print(f"{time.monotonic() - started:7.2f}s hdd {args.hdd_template} -> {target}", flush=True)
    set_pad("NONE")
    proc = None
    with log.open("w") as output:
        try:
            output.write("=== FINAL XBE/NCAA ENVIRONMENT ===\n")
            for key in sorted(env):
                if key.startswith(("XBE_", "NCAA_")):
                    output.write(f"{key}={env[key]}\n")
            output.write("=== END ENVIRONMENT ===\n")
            output.flush()
            proc = launch(args.timeout, env, output)
            with log.open() as reader:
                pending = ""
                vk_step_seen = None
                mode2_action_last = None

                def poll_log():
                    nonlocal pending, vk_step_seen
                    pending += reader.read()
                    lines = pending.split("\n")
                    pending = lines.pop()
                    for line in lines:
                        if "UIEVENT event=80000018 screen=1 " in line:
                            result["ready_event"] = True
                        if "UIEVENT event=80000000 screen=1 " in line:
                            match = re.search(r"\ba3=([0-9A-Fa-f]{8})\b", line)
                            if match:
                                screen = int(match.group(1), 16) & 0xFFFF
                                if screen == 0:
                                    result["team_select"] = True
                                elif screen == 1:
                                    result["controller_select"] = True
                        if "UIEVENT " in line and "screen=21 " in line:
                            result["screen21"] = True
                        if "UIEVENT " in line and "screen=14 " in line:
                            result["playcall"] = True
                        if "UITEXT" in line and "PRACTICE TYPE" in line.upper():
                            result["practice_setup"] = True
                        if "UIEVENT event=8000001C screen=1 " in line:
                            result["practice_entry"] = True
                        if "TEAMSEL step" in line:
                            match = re.search(r"\bteams=(\d+)/(\d+)", line)
                            if match:
                                result["teamsel_teams"] = [int(match.group(1)), int(match.group(2))]
                        if "ENGINE 38560 ENTER" in line:
                            result["engine_entry"] = True
                        if "ENGINE 38560 LEAVE" in line:
                            result["engine_leave"] = True
                        if "MODE " in line:
                            result["mode_lines"] += 1
                        if "FLAG 1CB280 idx=85 " in line:
                            result["flag_line"] = line.strip()
                        if "STATE 38560 LEAVE " in line:
                            result["state_line"] = line.strip()
                        if "MODE1 662E0 leave " in line and "phase=00000001 " in line:
                            result["phase1"] = True
                        if "MODE1 150C00 " in line and "state=00000005 " in line:
                            result["phase1_state5"] = True
                        if "P1 INIT150960 enter " in line:
                            match = re.search(r"\bc6=([0-9A-Fa-f]{2})/([0-9A-Fa-f]{2})", line)
                            if match:
                                result["controller_bytes"] = "%s/%s" % (match.group(1).upper(), match.group(2).upper())
                                result["controller_c6"] = [int(match.group(1), 16), int(match.group(2), 16)]
                        if "RENDER 9AB70 " in line:
                            match = re.search(r"\bteams=(\d+)/(\d+)", line)
                            if match:
                                result["teams"] = "%s/%s" % (match.group(1), match.group(2))
                                result["teams_pair"] = [int(match.group(1)), int(match.group(2))]
                            c6match = re.search(r"\bc6=([0-9A-Fa-f]{2})/([0-9A-Fa-f]{2})", line)
                            if c6match:
                                result["controller_bytes"] = "%s/%s" % (c6match.group(1).upper(), c6match.group(2).upper())
                                result["controller_c6"] = [int(c6match.group(1), 16), int(c6match.group(2), 16)]
                        if "FIELDGATE 2225A0" in line and "ret=1" in line:
                            result["field_gate_seen"] = True
                        if "field-state " in line:
                            result["field_draw_seen"] = True
                        if "MODE 7BA00 leave " in line:
                            match = re.search(r"\bindex=([0-9A-Fa-f]{8})\b", line)
                            if match:
                                next_mode = int(match.group(1), 16)
                                if next_mode == 5 and result["current_mode"] != 5:
                                    result["mode5_entries"] += 1
                                    result["mode5"] = True
                                if next_mode == 2 and result["current_mode"] != 2:
                                    result["mode2_entries"] += 1
                                if next_mode == 3 and result["current_mode"] != 3:
                                    result["mode3_entries"] = result.get("mode3_entries", 0) + 1
                                    result["mode3"] = True
                                if next_mode == 4 and result["current_mode"] != 4:
                                    result["mode4_entries"] = result.get("mode4_entries", 0) + 1
                                    result["mode4"] = True
                                if next_mode == 6 and result["current_mode"] != 6:
                                    result["mode6_entries"] = result.get("mode6_entries", 0) + 1
                                result["current_mode"] = next_mode
                                if args.vk_step_mode is not None and not result["vk_step_requested"]:
                                    if next_mode == args.vk_step_mode:
                                        if vk_step_seen is None:
                                            vk_step_seen = time.monotonic()
                                    else:
                                        vk_step_seen = None
                        if "guest trap" in line or "fault at guest address" in line:
                            result["guest_fault"] = True

                def wait(seconds, stop_on_engine=True):
                    deadline = time.monotonic() + seconds / TS
                    while time.monotonic() < deadline:
                        poll_log()
                        if proc.poll() is not None or result["guest_fault"]:
                            return False
                        if stop_on_engine and result["engine_entry"]:
                            return False
                        time.sleep(min(0.05, max(0, deadline - time.monotonic())))
                    poll_log()
                    return proc.poll() is None and not result["guest_fault"] and not (
                        stop_on_engine and result["engine_entry"])

                running = wait(26.4)
                for _ in range(4):
                    if not running:
                        break
                    set_pad("A")
                    running = wait(1.2)
                    set_pad("NONE")
                    running = running and wait(1.3)
                if running:
                    running = wait(2.2)
                if running and args.pre_start_down:
                    for _ in range(args.pre_start_down):
                        if not running:
                            break
                        set_pad("DOWN")
                        running = wait(0.25)
                        set_pad("NONE")
                        running = running and wait(0.2)
                if running:
                    set_pad("START")
                    running = wait(1.2)
                    set_pad("NONE")
                if running:
                    running = wait(args.post_start_wait)
                if running and args.menu_script:
                    token_map = {"D": "LSDOWN", "U": "LSUP", "d": "DOWN", "u": "UP", "A": "A", "B": "B", "X": "X", "Y": "Y", "K": "BLACK", "H": "WHITE", "l": "LEFT", "r": "RIGHT", "S": "START"}
                    def _expand(seq):
                        out = []
                        for t in seq.replace(" ", "").split(","):
                            if "x" in t and t.split("x", 1)[0] and t.split("x", 1)[1].isdigit():
                                base, n = t.split("x", 1)
                                out.extend([base] * int(n))
                            else:
                                out.append(t)
                        return out
                    for tok in _expand(args.menu_script):
                        if not running or not tok or result.get("practice_y_sent"):
                            break
                        if tok == "W":
                            running = wait(1.0)
                            continue
                        if tok == "P":
                            deadline = time.monotonic() + 30.0
                            while running and not result["playcall"] and time.monotonic() < deadline:
                                running = wait(0.1)
                            continue
                        if tok == "T":
                            deadline = time.monotonic() + 15.0
                            while running and not result["team_select"] and time.monotonic() < deadline:
                                running = wait(0.1)
                            continue
                        if tok == "C":
                            deadline = time.monotonic() + 15.0
                            while running and not result["controller_select"] and time.monotonic() < deadline:
                                running = wait(0.1)
                            continue
                        if tok == "V":
                            deadline = time.monotonic() + 15.0
                            while running and not (result["practice_setup"] or result["practice_entry"]) and time.monotonic() < deadline:
                                running = wait(0.1, stop_on_engine=False)
                            continue
                        if tok == "s":
                            set_pad("LEFT")
                            running = wait(0.5)
                            set_pad("NONE")
                            running = running and wait(1.5)
                            if running:
                                set_pad("A")
                                running = wait(0.5)
                                set_pad("NONE")
                                running = running and wait(0.5)
                            continue
                        if tok == "L":
                            set_pad("LSDOWN")
                            running = wait(1.2)
                            set_pad("NONE")
                            running = running and wait(0.5)
                            continue
                        if tok == "e":
                            set_pad("DOWN")
                            running = wait(0.12)
                            set_pad("NONE")
                            running = running and wait(0.5)
                            continue
                        if tok == "t":
                            set_pad("A")
                            running = wait(0.08)
                            set_pad("NONE")
                            running = running and wait(0.12)
                            continue
                        name = token_map.get(tok)
                        if not name:
                            continue
                        set_pad(name)
                        running = wait(0.35 if tok in "DUdu" else 0.25)
                        set_pad("NONE")
                        running = running and wait(1.2 if tok == "A" else 0.35)
                if running and args.menu_down:
                    for _ in range(args.menu_down):
                        if not running or (args.menu_route and result["team_select"]):
                            break
                        set_pad("LSDOWN")
                        running = wait(0.35)
                        set_pad("NONE")
                        running = running and wait(0.25)
                if args.start1 and running:
                    team_sent = False
                    for _ in range(4):
                        if not running: break
                        set_pad("A"); running = wait(0.5)
                        set_pad("NONE"); running = running and wait(2.0)
                        # the cadence walks through Team Select: send --team-script there
                        if running and args.team_script and result["team_select"] and not team_sent:
                            team_sent = True
                            for _tok in args.team_script.replace(" ", "").split(","):
                                if not running or not _tok:
                                    break
                                # BUTTON>SIDE:TEAM presses until Team Select shows that team on that side
                                # (0 = the first team of its log line, 1 = the second; needs XBE_TRACE_TEAMSEL)
                                _target = None
                                if ">" in _tok:
                                    _tok, _t = _tok.split(">", 1)
                                    _side, _team = _t.split(":")
                                    _target = (int(_side), int(_team))
                                _name, _, _gap = _tok.partition("@")
                                for _press in range(400 if _target else 1):
                                    if _target and (result.get("teamsel_teams") or [0, 0])[_target[0]] == _target[1]:
                                        break
                                    # a short press: held longer, Team Select's lists repeat
                                    set_pad(_name); running = wait(0.15)
                                    set_pad("NONE"); running = running and wait(max(0.1, float(_gap or 0.8) - 0.15))
                                    if not running:
                                        break
                    if running:
                        running = wait(4.2)
                        set_pad(args.start1_button); running = wait(0.5)
                        set_pad("NONE"); running = running and wait(0.3)
                for _ in range(0 if args.start1 else args.pulses):
                    if not running or (args.menu_route and result["team_select"]):
                        break
                    set_pad("A")
                    running = wait(0.5)
                    set_pad("NONE")
                    running = running and wait(0.12)
                set_pad("NONE")
                if args.menu_route and running:
                    if args.team_script and not result["team_select"]:
                        team_deadline = time.monotonic() + 45.0 / TS
                        while running and not result["team_select"] and time.monotonic() < team_deadline:
                            running = wait(0.2)
                    if running and result["team_select"] and wait(2):
                        if args.team_script:
                            for _tok in args.team_script.replace(" ", "").split(","):
                                if not running or not _tok:
                                    break
                                _name = _tok
                                _gap = 0.8
                                if "@" in _tok:
                                    _name, _dv = _tok.split("@", 1)
                                    _gap = float(_dv)
                                set_pad(_name)
                                running = wait(0.4)
                                set_pad("NONE")
                                running = running and wait(max(0.1, _gap - 0.4))
                        # Short pulses vary their phase relative to the UI tick.
                        # Release immediately when the next screen is observed.
                        for _ in range(args.menu_pulses):
                            if not running or result["controller_select"]:
                                break
                            set_pad("A")
                            until = time.monotonic() + 0.5 / TS
                            while (running and not result["controller_select"] and
                                   time.monotonic() < until):
                                running = wait(min(0.05, until - time.monotonic()))
                            set_pad("NONE")
                            if running and not result["controller_select"]:
                                running = wait(0.12)
                        # Fallback: START is the documented "Advance to
                        # Controller Select" on this screen; the A pulses miss
                        # its phase on some boots.
                        for _ in range(0 if args.menu_start_pulses == 0 else args.menu_start_pulses):
                            if not running or result["controller_select"]:
                                break
                            set_pad("START")
                            until = time.monotonic() + 0.5 / TS
                            while (running and not result["controller_select"] and
                                   time.monotonic() < until):
                                running = wait(min(0.05, until - time.monotonic()))
                            set_pad("NONE")
                            if running and not result["controller_select"]:
                                running = wait(0.2)
                        # Some boots ignore every early press on Team Select;
                        # keep trying, a slow cadence, until the next screen.
                        retry_end = time.monotonic() + args.menu_retry / TS
                        retry_n = 0
                        while running and not result["controller_select"] and time.monotonic() < retry_end:
                            set_pad("START" if retry_n % 3 == 2 else "A")
                            running = wait(0.5)
                            set_pad("NONE")
                            retry_n += 1
                            until = time.monotonic() + 1.5 / TS
                            while running and not result["controller_select"] and time.monotonic() < until:
                                running = wait(min(0.1, until - time.monotonic()))
                        if retry_n:
                            print(f"menu-retry: {retry_n} presses, controller_select={result['controller_select']}", flush=True)
                    until = time.monotonic() + args.engine_wait / TS
                    while (running and not result["controller_select"] and
                           time.monotonic() < until):
                        running = wait(min(0.1, until - time.monotonic()))
                    if running and result["controller_select"] and wait(args.commit_wait):
                        if args.stadium:
                            set_pad("Y")
                            running = wait(0.5)
                            set_pad("NONE")
                            running = running and wait(2.0)
                            if running:
                                set_pad("START")
                                running = wait(0.5)
                                set_pad("NONE")
                                running = running and wait(2.0)
                        if args.select_team:
                            if args.select_team != "A":
                                set_pad(args.select_team)
                                running = wait(0.5)
                                set_pad("NONE")
                                if running and wait(1.5):
                                    set_pad("A")
                                    running = wait(0.5)
                                    set_pad("NONE")
                                    running = running and wait(1.5)
                            else:
                                set_pad("A")
                                running = wait(0.5)
                                set_pad("NONE")
                                running = running and wait(1.5)
                        if running:
                            set_pad("START")
                            running = wait(0.5)
                            set_pad("NONE")
                if result["ready_event"] and not result["engine_entry"] and proc.poll() is None:
                    wait(args.engine_wait)
                if result["engine_entry"] and proc.poll() is None and not result["guest_fault"]:
                    _s2 = os.environ.get("XBE_TIME_SCALE_STAGE2", "")
                    if _s2:
                        try: TS = float(_s2)
                        except ValueError: pass
                    deadline = time.monotonic() + args.observe / TS
                    phase1_seen = None
                    phase1_action_time = None
                    state5_seen = None
                    mode5_seen = None
                    mode5_seen_entry = 0
                    mode5_acted_entry = 0
                    mode5_action_last = None
                    practice_y_at = None
                    practice_script_last = None
                    practice_script_n = 0
                    kick_seen = None
                    kick_last = None
                    mode3_seen = None
                    mode3_action_last = None
                    mode4_seen = None
                    mode4_action_last = None
                    mode4_stay = None
                    mode4_unstick_last = None
                    mode6_action_last = None
                    while time.monotonic() < deadline and proc.poll() is None and not result["guest_fault"]:
                        poll_log()
                        if (args.vk_step_mode is not None and vk_step_seen is not None and
                                result.get("vk_step_done", 0) < args.vk_step_count and
                                time.monotonic() - vk_step_seen >=
                                    args.vk_step_delay + result.get("vk_step_done", 0) * args.vk_step_interval):
                            trigger.write_text("capture\n")
                            result["vk_step_requested"] = True
                            result["vk_step_done"] = result.get("vk_step_done", 0) + 1
                            print(f"{time.monotonic() - started:7.2f}s request Vulkan draw capture", flush=True)
                        if result["phase1"] and phase1_seen is None:
                            phase1_seen = time.monotonic()
                        if result["phase1_state5"] and state5_seen is None:
                            state5_seen = time.monotonic()
                        if result["current_mode"] == 5 and result["mode5_entries"] != mode5_seen_entry:
                            mode5_seen = time.monotonic()
                            mode5_seen_entry = result["mode5_entries"]
                        if result["current_mode"] == 2 and kick_seen is None:
                            kick_seen = time.monotonic()
                        if (args.phase1_action and phase1_seen is not None and
                                not result["phase1_state5"] and
                                result.get("phase1_action_count", 0) < 10 and
                                time.monotonic() - phase1_seen >= args.phase1_delay / TS and
                                (phase1_action_time is None or
                                 time.monotonic() - phase1_action_time >= 2.0 / TS)):
                            set_pad(args.phase1_action)
                            result["phase1_action_sent"] = True
                            result["phase1_action_count"] = result.get("phase1_action_count", 0) + 1
                            phase1_action_time = time.monotonic()
                            wait(min(0.5, max(0, deadline - time.monotonic())), stop_on_engine=False)
                            set_pad("NONE")
                        if (args.state5_action and state5_seen is not None and not result["mode5"] and
                                not result["state5_action_sent"] and
                                time.monotonic() - state5_seen >= args.state5_delay / TS):
                            set_pad(args.state5_action)
                            result["state5_action_sent"] = True
                            wait(min(0.5, max(0, deadline - time.monotonic())), stop_on_engine=False)
                            set_pad("NONE")
                        if (args.phase1_followup and phase1_action_time is not None and not result["mode5"] and
                                not result["phase1_followup_sent"] and
                                time.monotonic() - phase1_action_time >= args.phase1_followup_delay / TS):
                            set_pad(args.phase1_followup)
                            result["phase1_followup_sent"] = True
                            wait(min(0.5, max(0, deadline - time.monotonic())), stop_on_engine=False)
                            set_pad("NONE")
                        if ((args.mode5_script or args.mode5_action) and mode5_seen is not None and
                                result["current_mode"] == 5):
                            m5seq = None
                            if args.mode5_script:
                                m5seq = []
                                for _tok in args.mode5_script.replace(" ", "").split(","):
                                    if not _tok:
                                        continue
                                    _d = None
                                    if "@" in _tok:
                                        _tok, _dv = _tok.split("@", 1)
                                        _d = float(_dv)
                                    m5seq.append((_tok, _d))
                            m5n = len(m5seq) if m5seq else args.mode5_actions
                            _m5i = result.get("mode5_action_count", 0)
                            _m5want = m5seq[_m5i][0] if m5seq and _m5i < m5n else args.mode5_action
                            _m5gap = (m5seq[_m5i][1] if m5seq and _m5i < m5n and m5seq[_m5i][1] is not None
                                      else args.mode5_interval / TS)
                            if m5seq and _m5i < m5n and m5seq[_m5i][1] is not None:
                                _m5gap = m5seq[_m5i][1] / TS
                            _m5gate = (m5seq is None and mode5_acted_entry != mode5_seen_entry)
                            if (_m5i < m5n and (m5seq is not None or _m5gate) and
                                    time.monotonic() - mode5_seen >= args.mode5_delay / TS and
                                    (mode5_action_last is None or
                                     time.monotonic() - mode5_action_last >= _m5gap)):
                                set_pad(_m5want)
                                result["mode5_action_sent"] = True
                                result["mode5_action_count"] += 1
                                mode5_acted_entry = mode5_seen_entry
                                mode5_action_last = time.monotonic()
                                wait(min(0.5, max(0, deadline - time.monotonic())), stop_on_engine=False)
                                set_pad("NONE")
                        if (args.practice_y or args.practice_script) and result["practice_entry"]:
                            pseq = None
                            if args.practice_script:
                                pseq = []
                                for _tok in args.practice_script.replace(" ", "").split(","):
                                    if not _tok:
                                        continue
                                    _d = None
                                    if "@" in _tok:
                                        _tok, _dv = _tok.split("@", 1)
                                        _d = float(_dv)
                                    pseq.append((_tok, _d))
                            pn = len(pseq) if pseq else 1
                            _pi = practice_script_n if pseq else (1 if result.get("practice_y_sent") else 0)
                            if _pi < pn:
                                _pwant = pseq[_pi][0] if pseq else "Y"
                                _pgap = (pseq[_pi][1] if pseq and pseq[_pi][1] is not None
                                         else args.practice_y_delay)
                                if practice_script_last is None or time.monotonic() - practice_script_last >= _pgap:
                                    set_pad(_pwant)
                                    practice_script_n += 1
                                    practice_script_last = time.monotonic()
                                    if not pseq:
                                        result["practice_y_sent"] = True
                                    wait(min(0.3, max(0, deadline - time.monotonic())), stop_on_engine=False)
                                    set_pad("NONE")
                        # a script token may carry a per-token delay: WHITE@0.5 waits 0.5 s
                        # after the previous send instead of --mode2-interval
                        m2seq = None
                        if args.mode2_script:
                            m2seq = []
                            for _tok in args.mode2_script.replace(" ", "").split(","):
                                if not _tok:
                                    continue
                                _d = None
                                if "@" in _tok:
                                    _tok, _dv = _tok.split("@", 1)
                                    _d = float(_dv)
                                m2seq.append((_tok, _d))
                        m2n = len(m2seq) if m2seq else args.mode2_actions
                        _m2i = result.get("mode2_action_count", 0)
                        _m2want = m2seq[_m2i][0] if m2seq and _m2i < m2n else args.mode2_action
                        _m2gap = (m2seq[_m2i][1] if m2seq and _m2i < m2n and m2seq[_m2i][1] is not None
                                  else args.mode2_interval / TS)
                        if m2seq and _m2i < m2n and m2seq[_m2i][1] is not None:
                            _m2gap = m2seq[_m2i][1] / TS
                        if ((m2seq or args.mode2_action) and result["current_mode"] == 2 and
                                _m2i < m2n and
                                (mode2_action_last is None or
                                 time.monotonic() - mode2_action_last >= _m2gap)):
                            set_pad(_m2want)
                            result["mode2_action_sent"] = True
                            result["mode2_action_count"] = result.get("mode2_action_count", 0) + 1
                            mode2_action_last = time.monotonic()
                            wait(min(0.5, max(0, deadline - time.monotonic())), stop_on_engine=False)
                            set_pad("NONE")
                        if (args.mode6_action and result["current_mode"] == 6 and
                                (mode6_action_last is None or
                                 time.monotonic() - mode6_action_last >= args.mode6_interval / TS)):
                            set_pad(args.mode6_action)
                            result["mode6_action_count"] = result.get("mode6_action_count", 0) + 1
                            mode6_action_last = time.monotonic()
                            wait(min(0.5, max(0, deadline - time.monotonic())), stop_on_engine=False)
                            set_pad("NONE")
                        if (result["current_mode"] == 3 and mode3_seen is None):
                            mode3_seen = time.monotonic()
                        if (args.mode3_action and mode3_seen is not None and result["current_mode"] == 3 and
                                result.get("mode3_action_count", 0) < args.mode3_actions and
                                time.monotonic() - mode3_seen >= args.mode3_delay / TS and
                                (mode3_action_last is None or
                                 time.monotonic() - mode3_action_last >= args.mode3_interval / TS)):
                            set_pad(args.mode3_action)
                            result["mode3_action_sent"] = True
                            result["mode3_action_count"] = result.get("mode3_action_count", 0) + 1
                            mode3_action_last = time.monotonic()
                            wait(min(0.5, max(0, deadline - time.monotonic())), stop_on_engine=False)
                            set_pad("NONE")
                        if (result["current_mode"] == 4 and mode4_seen is None):
                            mode4_seen = time.monotonic()
                        if result["current_mode"] != 4:
                            mode4_stay = None
                        elif mode4_stay is None:
                            mode4_stay = time.monotonic()
                        if (args.mode4_unstick > 0 and mode4_stay is not None and
                                time.monotonic() - mode4_stay >= args.mode4_unstick / TS and
                                (mode4_unstick_last is None or time.monotonic() - mode4_unstick_last >= 3.0 / TS)):
                            set_pad("A")
                            result["mode4_unstick_presses"] = result.get("mode4_unstick_presses", 0) + 1
                            mode4_unstick_last = time.monotonic()
                            wait(min(0.5, max(0, deadline - time.monotonic())), stop_on_engine=False)
                            set_pad("NONE")
                        m4seq = args.mode4_script.replace(" ", "").split(",") if args.mode4_script else None
                        m4n = len(m4seq) if m4seq else args.mode4_actions
                        if ((m4seq or args.mode4_action) and mode4_seen is not None and result["current_mode"] == 4 and
                                result.get("mode4_action_count", 0) < m4n and
                                time.monotonic() - mode4_seen >= args.mode4_delay / TS and
                                (mode4_action_last is None or
                                 time.monotonic() - mode4_action_last >= args.mode4_interval / TS)):
                            m4tok = m4seq[result.get("mode4_action_count", 0)] if m4seq else args.mode4_action
                            set_pad(m4tok)
                            result["mode4_action_sent"] = True
                            result["mode4_action_count"] = result.get("mode4_action_count", 0) + 1
                            mode4_action_last = time.monotonic()
                            wait(min(args.mode4_hold, max(0, deadline - time.monotonic())), stop_on_engine=False)
                            set_pad("NONE")
                        if (args.kick and kick_seen is not None and result["current_mode"] == 2 and
                                result["kick_pulses_sent"] < 3 and
                                time.monotonic() - kick_seen >= args.kick_delay / TS and
                                (kick_last is None or time.monotonic() - kick_last >= args.kick_interval / TS)):
                            kick_last = time.monotonic()
                            set_pad("A")
                            result["kick_pulses_sent"] += 1
                            wait(min(0.5, max(0, deadline - time.monotonic())), stop_on_engine=False)
                            set_pad("NONE")
                        time.sleep(min(0.05, max(0, deadline - time.monotonic())))
                poll_log()
        except OSError as exc:
            result["driver_error"] = str(exc)
            print(f"probe I/O error: {exc}", file=sys.stderr, flush=True)
        finally:
            try:
                set_pad("NONE")
            except OSError as exc:
                print(f"could not release scripted pad: {exc}", file=sys.stderr, flush=True)
            if proc is not None:
                if proc.poll() is None:
                    try:
                        stop(proc, hard=False)
                        result["stopped_by_driver"] = True
                    except ProcessLookupError:
                        pass
                try:
                    proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    try:
                        stop(proc, hard=True)
                    except ProcessLookupError:
                        pass
                    proc.wait()
                result["process_returncode"] = proc.returncode
    result.update(scene_gate(result.get("teams_pair"), result.get("controller_c6")))
    frame_files = sorted((directory / "frames").glob("*.bmp")) if (directory / "frames").is_dir() else []
    result["field_frame_count"] = len(frame_files)
    if result.get("field_draw_seen") and not frame_files:
        result["driver_error"] = result["driver_error"] or "field draw reached without a captured frame"
    try:
        (directory / "result.json").write_text(json.dumps(result, indent=2) + "\n")
    except OSError as exc:
        result["driver_error"] = result["driver_error"] or str(exc)
        print(f"could not write probe result: {exc}", file=sys.stderr, flush=True)
    print(json.dumps(result, indent=2))
    return 0 if (result["engine_leave"] and not result["guest_fault"] and not result["driver_error"] and
                 (result["stopped_by_driver"] or result.get("process_returncode") == 0)) else 1


if __name__ == "__main__":
    raise SystemExit(main())
