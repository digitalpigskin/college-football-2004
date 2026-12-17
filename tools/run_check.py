#!/usr/bin/env python3
"""Pass/fail health check of a scripted run, from its game.log (and frames, if any).

    tools/run_check.py <run dir or game.log> [--json out.json] [limits...]

Meant for after a runtime change: run scripts/play-route.sh (or scripts/regress.sh, which
does both), then check the run before handing the build to a person. The checks read only
log lines the runtime already writes when these switches are set:

  XBE_TRACE_MODE=1             mode-manager entries (play-route.sh sets it)
  XBE_TRACE_FILEIO_MATCH=spchdata   every commentary archive read (#116)
  XBE_VK_TRACE_PACING=1        per-second present and title-frame timing (#108)

Checks (FAIL makes the exit status 1; INFO never does):
  crash        no guest trap, host exception, guest fault, unhandled guest exception
               or Vulkan device loss
  field        the run reached play call (mode 5) and the field (mode 2) at least
               --min-plays times
  play-gaps    once on the field, no stretch longer than --max-play-gap seconds without
               a play-call screen (a stuck game: delay of game, a hang, a stuck menu)
  sound-gaps   once on the field, the count of started sound buffers (dsound plays=,
               logged with XBE_TRACE_DSOUND=1)
               never stays flat longer than --max-sound-gap seconds
  speech-gaps  once on the field, no stretch longer than --max-speech-gap seconds without
               a commentary read (only with XBE_TRACE_FILEIO_MATCH=spchdata)
  frames       no two consecutive periodic captures are near-uniform images (all black,
               all white or one colour), which is what a lost render target or a dead swap
               chain looks like; single black frames at fades and loads are normal
  pacing       INFO: presents per second on the field, the slowest present intervals and, with
               XBE_VK_TRACE_GPU_TIME=1, GPU time per present. The present right after a periodic
               frame capture is left out: the capture's readback stalls it, and a player never
               hits that.
"""
import argparse
import json
import pathlib
import re
import sys

TS = re.compile(r"^\[\s*([0-9.]+)\]")
CRASH = re.compile(r"guest trap at|exception [0-9A-Fa-f]{8} at|fault at guest address|"
                   r"RtlRaiseException .* not handled|DEVICE_LOST|device lost", re.I)
MODE = re.compile(r"MODE 7B990 enter .*?index=([0-9A-Fa-f]{8})")
PLAYS = re.compile(r"dsound: mix .*?\bplays=(\d+)")
SPEECH = re.compile(r"FILEIO-MATCH read file=\S*spchdata")
PRESENT_SEC = re.compile(r"vk-pacing: present \d+: (\d+) frames, mean ([0-9.]+) ms, max ([0-9.]+) ms")
SLOW = re.compile(r"vk-pacing: slow present (\d+): ([0-9.]+) ms")
CAPTURE = re.compile(r"front capture .*\(present (\d+)")
GPU = re.compile(r"\| gpu ([0-9.]+) ms/present")


def longest_gap(times, start, end):
    """Longest interval inside [start, end] not containing any of `times`, and where it starts."""
    pts = [start] + [t for t in times if start <= t <= end] + [end]
    best, at = 0.0, start
    for a, b in zip(pts, pts[1:]):
        if b - a > best:
            best, at = b - a, a
    return best, at


def frame_check(frames):
    try:
        import numpy as np
        from PIL import Image
    except ImportError:
        return "INFO", "numpy/Pillow not available; frames not checked", {}
    # Only the periodic guest-frame captures. step_present_* are gate-flash shots, the white
    # frame the game itself shows as a play starts; *_host are the scaled host copies.
    files = sorted(f for f in frames.glob("front_*.bmp") if not f.stem.endswith("_host"))
    bad, uniform = [], []
    for f in files:
        try:
            a = np.asarray(Image.open(f).convert("RGB").reduce(4), dtype=np.float32)
        except Exception as e:  # unreadable capture: report, don't crash the check
            bad.append((f.name, "unreadable: %s" % e))
            continue
        uniform.append(a.std() < 2.0)
        if uniform[-1]:
            bad.append((f.name, "uniform, mean %.0f" % a.mean()))
    detail = {"frames": len(files), "uniform": bad[:20]}
    if not files:
        return "INFO", "no frames captured", detail
    # Fades and loads give single black frames; two in a row after the first is a blank screen.
    runs = [files[i].name for i in range(2, len(files)) if uniform[i] and uniform[i - 1]]
    if runs:
        return "FAIL", "consecutive near-uniform frames ending at %s (%d uniform of %d)" % (
            runs[0], len(bad), len(files)), detail
    return "PASS", "%d frames, %d near-uniform, never two in a row" % (len(files), len(bad)), detail


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("run", type=pathlib.Path, help="run directory (with game.log, frames/) or a game.log")
    ap.add_argument("--json", type=pathlib.Path, help="also write the results as JSON here")
    ap.add_argument("--min-plays", type=int, default=3)
    ap.add_argument("--max-play-gap", type=float, default=240.0)
    ap.add_argument("--max-sound-gap", type=float, default=90.0)
    ap.add_argument("--max-speech-gap", type=float, default=120.0)
    ap.add_argument("--no-frames", action="store_true", help="skip the frame check")
    args = ap.parse_args()

    log = args.run if args.run.is_file() else args.run / "game.log"
    frames = log.parent / "frames"
    crashes, mode_changes, plays, speech, pacing = [], [], [], [], []
    slow, captured, gpu = [], set(), []
    last_mode, last_plays, last_t = None, None, 0.0
    speech_traced = False
    with open(log, errors="replace") as fh:
        for line in fh:
            m = TS.match(line)
            if not m:
                if "XBE_TRACE_FILEIO_MATCH=spchdata" in line:
                    speech_traced = True
                continue
            t = float(m.group(1))
            last_t = t
            if CRASH.search(line):
                crashes.append((t, line.strip()[:200]))
            m = MODE.search(line)
            if m:
                mode = int(m.group(1), 16)
                if mode != last_mode:
                    mode_changes.append((t, mode))
                    last_mode = mode
                continue
            m = PLAYS.search(line)
            if m:
                n = int(m.group(1))
                if n != last_plays:
                    plays.append(t)
                    last_plays = n
                continue
            if SPEECH.search(line):
                speech.append(t)
                speech_traced = True
                continue
            m = PRESENT_SEC.search(line)
            if m:
                pacing.append((t, int(m.group(1)), float(m.group(3))))
                g = GPU.search(line)
                if g:
                    gpu.append((t, float(g.group(1))))
                continue
            m = SLOW.search(line)
            if m:
                slow.append((t, int(m.group(1)), float(m.group(2))))
                continue
            m = CAPTURE.search(line)
            if m:
                captured.add(int(m.group(1)))

    results = []

    def add(name, status, text, detail=None):
        results.append({"check": name, "status": status, "text": text, "detail": detail or {}})

    add("crash", "FAIL" if crashes else "PASS",
        "%d crash lines, first at %.1f s: %s" % (len(crashes), crashes[0][0], crashes[0][1]) if crashes
        else "no trap, exception, fault or device loss", {"lines": crashes[:10]})

    calls = [t for t, mode in mode_changes if mode == 5]
    fields = [t for t, mode in mode_changes if mode == 2]
    first_field = min(calls + fields) if (calls or fields) else None
    ok = len(calls) >= args.min_plays and len(fields) >= args.min_plays
    add("field", "PASS" if ok else "FAIL",
        "%d play-call and %d field entries (need %d), first at %s" %
        (len(calls), len(fields), args.min_plays, "%.1f s" % first_field if first_field else "never"))

    if first_field is not None:
        gap, at = longest_gap(calls, first_field, last_t)
        add("play-gaps", "PASS" if gap <= args.max_play_gap else "FAIL",
            "longest stretch without a play call %.0f s, from %.0f s (limit %.0f)" % (gap, at, args.max_play_gap))
        gap, at = longest_gap(plays, first_field, last_t)
        add("sound-gaps", "PASS" if gap <= args.max_sound_gap else "FAIL",
            "longest stretch with no new sound buffer started %.0f s, from %.0f s (limit %.0f)" %
            (gap, at, args.max_sound_gap))
        if speech_traced:
            gap, at = longest_gap(speech, first_field, last_t)
            add("speech-gaps", "PASS" if gap <= args.max_speech_gap else "FAIL",
                "%d commentary reads; longest stretch without one %.0f s, from %.0f s (limit %.0f)" %
                (len(speech), gap, at, args.max_speech_gap))
        else:
            add("speech-gaps", "INFO", "commentary reads not traced (XBE_TRACE_FILEIO_MATCH=spchdata)")
        field_pacing = [p for p in pacing if p[0] >= first_field]
        if field_pacing:
            rates = sorted(p[1] for p in field_pacing)
            field_slow = [p for p in slow if p[0] >= first_field]
            played = [p for p in field_slow if p[1] - 1 not in captured]
            worst = sorted(played, key=lambda p: -p[2])[:5]
            text = "field: %d seconds, presents/s median %d, lowest %d; slowest presents %s" % (
                len(rates), rates[len(rates) // 2], rates[0],
                ", ".join("%.0f ms at %.0f s" % (p[2], p[0]) for p in worst) or "none over 20 ms")
            if len(played) != len(field_slow):
                text += " (%d after a frame capture left out)" % (len(field_slow) - len(played))
            field_gpu = sorted(g for t, g in gpu if t >= first_field)
            if field_gpu:
                text += "; gpu ms/present median %.2f, max %.2f" % (
                    field_gpu[len(field_gpu) // 2], field_gpu[-1])
            add("pacing", "INFO", text)
        else:
            add("pacing", "INFO", "not traced (XBE_VK_TRACE_PACING=1)")
    else:
        for name in ("play-gaps", "sound-gaps", "speech-gaps", "pacing"):
            add(name, "FAIL" if name != "pacing" else "INFO", "never reached the field")

    if not args.no_frames and frames.is_dir():
        add("frames", *frame_check(frames))

    for r in results:
        print("%-5s %-11s %s" % (r["status"], r["check"], r["text"]))
    print("log covers %.0f s" % last_t)
    if args.json:
        args.json.write_text(json.dumps({"log": str(log), "seconds": last_t, "results": results}, indent=1))
    return 1 if any(r["status"] == "FAIL" for r in results) else 0


if __name__ == "__main__":
    sys.exit(main())
