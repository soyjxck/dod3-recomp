#!/usr/bin/env python3
"""Check a photo mode regression run in a mission with the player on foot.

Start with default mouse look, auto-freeze and DOD3_PHOTOMODE_TEST_FILE
pointing to an empty file. Press F6, check the pointer is visible, and
replace the file with each of these commands in order, a second apart:
pose 1, pose 4, freeze 0, pose 8, pose 20. Press F6 again, then run
python tools/test_photo_poses.py dod3.log. Use a native build.
"""
from pathlib import Path
import sys


def check(log):
    pending = None
    played = 0
    frozen = False
    states = set()
    for line in log.splitlines():
        if line == "[photomode] on":
            pending, played, frozen, states = None, 0, False, set()
        elif line.startswith("[freecam] world held still"):
            frozen = True
        elif line.startswith("[freecam] world running again"):
            frozen = False
        elif line.startswith("[photomode] test: pose "):
            if pending is not None:
                sys.exit(f"Pose {pending} never started")
            pending = int(line.split()[-1])
        elif line.startswith("[photomode] pose playing ") and pending is not None:
            states.add(frozen)
            played += 1
            pending = None
        elif line == "[photomode] pose restored to game animation":
            if played >= 4 and pending is None and len(states) == 2:
                return
    sys.exit("Expected four poses across frozen and running play, then restoration")


if __name__ == "__main__":
    check(Path(sys.argv[1]).read_text(encoding="utf-8", errors="replace"))
    print("Photo mode poses and restoration passed")
