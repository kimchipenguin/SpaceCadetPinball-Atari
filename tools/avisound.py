#!/usr/bin/env python3
"""List the sounds in the audio track of a Hatari AVI recording.

    tools/avisound.py <file.avi>

Prints each stretch of sound with its start time, length and pitch
(autocorrelation), so tests can check which effects were played."""
import struct
import sys


def audio(path):
    """The PCM of the audio stream.  Hatari does not pad odd chunks to an
    even length, so the '01wb' chunks are searched for instead of walking
    the RIFF tree."""
    d = open(path, 'rb').read()
    i = d.index(b'auds')
    f = d.index(b'strf', i)
    _, ch, rate, _, _, bits = struct.unpack('<HHIIHH', d[f + 8:f + 24])
    assert bits == 16
    pcm = bytearray()
    p = d.index(b'movi')
    while True:
        p = d.find(b'01wb', p)
        if p < 0:
            break
        n, = struct.unpack('<I', d[p + 4:p + 8])
        if n < 1 << 20:
            pcm += d[p + 8:p + 8 + n]
            p += 8 + n
        else:
            p += 4
    s = struct.unpack('<%dh' % (len(pcm) // 2), bytes(pcm[:len(pcm) // 2 * 2]))
    mono = [sum(s[i:i + ch]) / ch for i in range(0, len(s) - ch + 1, ch)]
    return rate, mono


def pitch(x, rate):
    best, lag_best = None, 0
    for lag in range(rate // 2000, rate // 100):
        c = sum(x[i] * x[i + lag] for i in range(0, len(x) - lag, 2))
        if best is None or c > best:
            best, lag_best = c, lag
    return rate / lag_best if lag_best else 0


def main():
    rate, m = audio(sys.argv[1])
    win = rate // 100                       # 10 ms
    level = [max(abs(v) for v in m[i:i + win]) if m[i:i + win] else 0
             for i in range(0, len(m), win)]
    th = max(level) * 0.1 if level else 0
    i = 0
    while i < len(level):
        if level[i] > th and level[i] > 200:
            j = i
            while j < len(level) and level[j] > th * 0.5:
                j += 1
            seg = m[i * win:j * win]
            print('%6.2f s  %4d ms  %4.0f Hz  peak %d' % (
                i / 100, (j - i) * 10, pitch(seg[:rate // 10], rate), max(level[i:j])))
            i = j
        else:
            i += 1


if __name__ == '__main__':
    main()
