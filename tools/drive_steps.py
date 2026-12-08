#!/usr/bin/env python3
"""Drive a running NCAA2004 step-pad file (NCAA_STEP=/path).

Usage:
    tools/drive_steps.py /tmp/ncaa_pad --wait 12 DOWNx2 A
    tools/drive_steps.py /tmp/ncaa_pad --delay 1.5 START A A RIGHT A

Tokens are the StepPad names in src/common/game_info.cpp. The script writes the token,
waits for the pulse train plus `--delay`, then writes NONE. It never opens the game.
"""
import argparse
import pathlib
import time

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("pad")
    ap.add_argument("tokens", nargs="+")
    ap.add_argument("--wait", type=float, default=0.0)
    ap.add_argument("--delay", type=float, default=1.0)
    a = ap.parse_args()
    path = pathlib.Path(a.pad)
    time.sleep(a.wait)
    for token in a.tokens:
        if token.startswith("SLEEP:"):
            time.sleep(float(token.split(":", 1)[1])); continue
        path.write_text(token + "\n")
        print("token", token, flush=True)
        time.sleep(a.delay)
        path.write_text("NONE\n")
        time.sleep(0.2)
    path.write_text("NONE\n")

if __name__ == "__main__":
    main()
