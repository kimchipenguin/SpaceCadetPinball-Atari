#!/usr/bin/env python3
"""Which game samples are in a Hatari AVI recording? For each stretch of sound
(tools/avisound.py) the best-matching data/SOUND*.WAV by normalised
cross-correlation of the first 150 ms.  Needs numpy."""
import glob, os, struct, sys, wave
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
import avisound

def load_wav(p):
    w = wave.open(p)
    d = np.frombuffer(w.readframes(w.getnframes()), np.uint8).astype(float) - 128
    return w.getframerate(), d

def main():
    rate, pcm = avisound.audio(sys.argv[1])
    a = np.array(pcm, float)  # avisound.audio gives mono already
    sounds = {}
    for p in glob.glob(os.path.join(sys.argv[2], 'SOUND*.WAV')):
        r, d = load_wav(p)
        n = int(len(d) * rate / r)
        sounds[os.path.basename(p)] = np.interp(np.arange(n) * r / rate, np.arange(len(d)), d)
    # stretches: |a| above threshold
    env = np.abs(a) > 300
    i = 0; L = len(a)
    while i < L:
        if not env[i]: i += 1; continue
        j = i
        quiet = 0
        while j < L and quiet < rate // 20:
            quiet = quiet + 1 if not env[j] else 0
            j += 1
        seg = a[max(0, i - int(0.01 * rate)):i + int(0.25 * rate)]
        best = []
        for name, s in sounds.items():
            ref = s[:len(seg)]
            if len(ref) < len(seg) // 2: continue
            m = min(len(ref), len(seg))
            best_c = 0
            y = ref[:int(0.12 * rate)]
            for off in range(0, len(seg) - len(y), 4):  # where in the stretch it starts
                x = seg[off:off + len(y)]
                if len(x) < 100: continue
                c = np.dot(x, y) / (np.linalg.norm(x) * np.linalg.norm(y) + 1e-9)
                best_c = max(best_c, c)
            best.append((best_c, name))
        best.sort(reverse=True)
        print(f'{i / rate:7.2f} s {1000 * (j - i) / rate:6.0f} ms  ' + ', '.join(f'{n} {c:.2f}' for c, n in best[:2]))
        i = j

main()
