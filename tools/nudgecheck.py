#!/usr/bin/env python3
"""Compares Hatari shots of tools/hatari_run.sh nudge: per shot the table edges
(row 240 / column 200) and whether the score panel (screen x >= 384) changed
against the first shot, outside the score/message boxes that change in play."""
import subprocess, sys
W, H = 640, 480
def load(p):
    return subprocess.run(['magick', p, '-depth', '8', 'rgb:-'], capture_output=True).stdout
shots = sys.argv[1:]
base = load(shots[0])
for p in shots:
    d = load(p)
    lum = lambda x, y: sum(d[(y * W + x) * 3:(y * W + x) * 3 + 3])
    left = next(x for x in range(W) if lum(x, 240) > 60)
    top = next(y for y in range(H) if lum(200, y) > 60)
    # panel frame: the right border column and the logo area, which never change
    diff = sum(1 for y in range(40, 200) for x in range(384, 640)
               if d[(y * W + x) * 3:(y * W + x) * 3 + 3] != base[(y * W + x) * 3:(y * W + x) * 3 + 3])
    print(f'{p.split("/")[-1]}: table left {left} top {top}, panel logo pixels changed {diff}')
