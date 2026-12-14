#!/usr/bin/env python3
"""Summarize XBE_PROF_TITLE samples from a run log.

  python3 tools/title_prof.py <log> [binary] [--top N] [--min-ms MS]

The log's `title-prof:` lines hold, for each title frame over 20 ms, the presenting thread's sampled
instruction pointers (`self`) and the code addresses found on its stack (`stack`), as offsets from the
program's start. This resolves them with `nm` against the binary that wrote the log (default
out/build/linux-release/NCAA2004) and totals them over all slow frames:

  self   where the CPU time was spent (the innermost function)
  stack  which functions were running or on the stack (callers included; an approximation, since the
         stack scan can also find stale return addresses)
"""
import argparse
import bisect
import collections
import re
import subprocess
import sys

LINE = re.compile(r"title-prof: frame (\d+) ([0-9.]+) ms, (\d+) samples, (self|stack):(.*)")


def symbols(binary):
    out = subprocess.run(["nm", "-C", "--defined-only", binary], capture_output=True, text=True, check=True).stdout
    syms, etext = [], None
    for row in out.splitlines():
        parts = row.split(" ", 2)
        if len(parts) != 3:
            continue
        if parts[2] == "etext":
            etext = int(parts[0], 16)
        elif parts[1] in "tTwW":
            syms.append((int(parts[0], 16), parts[2]))
    syms.sort()
    return [a for a, _ in syms], [n for _, n in syms], etext


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("log")
    ap.add_argument("binary", nargs="?", default="out/build/linux-release/NCAA2004")
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--min-ms", type=float, default=0.0, help="only frames at least this long")
    args = ap.parse_args()

    addrs, names, etext = symbols(args.binary)

    def name(off):
        # the interrupted pc can be outside the program: in libc, SDL or the GPU driver
        if etext is not None and off >= etext:
            return "(outside the program: system libraries, driver)"
        i = bisect.bisect_right(addrs, off) - 1
        return names[i] if i >= 0 else f"?{off:x}"

    frames = {}
    totals = {"self": collections.Counter(), "stack": collections.Counter()}
    with open(args.log, errors="replace") as f:
        for row in f:
            m = LINE.search(row)
            if not m or float(m.group(2)) < args.min_ms:
                continue
            frame, ms, samples, kind = int(m.group(1)), float(m.group(2)), int(m.group(3)), m.group(4)
            frames[frame] = (ms, samples)
            per = collections.Counter()
            for item in m.group(5).split():
                off, n = item.split(":")
                sym = name(int(off, 16))
                # stack: one function can show up at several return addresses in one sample; the most
                # frequent of them stands for the function (an undercount rather than a double count)
                per[sym] = per[sym] + int(n) if kind == "self" else max(per[sym], int(n))
            totals[kind].update(per)

    if not frames:
        sys.exit("no title-prof lines (run with XBE_PROF_TITLE=1)")
    nsamples = sum(s for _, s in frames.values())
    print(f"{len(frames)} slow title frames, {nsamples} samples (~1 per ms of title-thread CPU), "
          f"frame ms median {sorted(ms for ms, _ in frames.values())[len(frames) // 2]:.1f}")
    for kind in ("self", "stack"):
        print(f"\n{kind}:")
        for sym, n in totals[kind].most_common(args.top):
            print(f"  {n:6d}  {100.0 * n / nsamples:5.1f}%  {sym}")


if __name__ == "__main__":
    main()
