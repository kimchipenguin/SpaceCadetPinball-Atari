#!/usr/bin/env python3
"""Checks the MIDI bytes the game sent (its own log) against PINBALL.MID.

usage: midicheck.py PINBALL.MID midilog.bin

midilog.bin: MIDILOG=1 tools/hatari_run.sh ... (5 bytes per byte sent: the
Timer A tick, then the byte).

Rebuilds the byte stream the game sends (all tracks merged, note-off as
note-on velocity 0, running status; see atari/midi_out.cpp) and compares the
captured bytes with it: they must be a prefix of the song (stops add
controller messages; after them the song starts again from the beginning).
The ticks give the timing: tempo, and how late each byte went out against
its place in the song (MIDI itself needs 0.32 ms per byte).
"""
import struct
import sys


def vlq(d, p):
    v = 0
    while True:
        b = d[p]
        p += 1
        v = (v << 7) | (b & 127)
        if b < 128:
            return v, p


def song(path):
    d = open(path, 'rb').read()
    ntr, div = struct.unpack('>HH', d[10:14])
    p = 8 + struct.unpack('>I', d[4:8])[0]
    events, tempos, order = [], [(0, 500000)], 0
    for _ in range(ntr):
        ln = struct.unpack('>I', d[p + 4:p + 8])[0]
        q, end, tick, rs = p + 8, p + 8 + ln, 0, 0
        while q < end:
            dt, q = vlq(d, q)
            tick += dt
            b = d[q]
            if b == 0xff:
                ty = d[q + 1]
                l, q2 = vlq(d, q + 2)
                if ty == 0x51:
                    tempos.append((tick, int.from_bytes(d[q2:q2 + 3], 'big')))
                q = q2 + l
                continue
            if b in (0xf0, 0xf7):
                l, q2 = vlq(d, q + 1)
                q = q2 + l
                continue
            if b & 0x80:
                rs = b
                q += 1
            k = rs & 0xf0
            n = 1 if k in (0xc0, 0xd0) else 2
            data = [rs] + list(d[q:q + n])
            if k == 0x80:
                data = [0x90 | (rs & 15), data[1], 0]
            events.append((tick, order, data))
            order += 1
            q += n
        p = end
    events.sort(key=lambda e: (e[0], e[1]))
    tempos.sort()

    def us(tick):
        t, at, tempo = 0.0, 0, 500000
        for tt, tp in tempos:
            if tt >= tick:
                break
            t += (tt - at) * tempo / div
            at, tempo = tt, tp
        return t + (tick - at) * tempo / div

    out, times, running = [], [], None
    for i, (tick, _, data) in enumerate(events):
        skip = i > 0 and data[0] == running
        for b in data[1:] if skip else data:
            out.append(b)
            times.append(us(tick) / 1e6)
        running = data[0]
    return bytes(out), times


TICK_S = 4 * 246 / 2457600  # Timer A tick (atari/midi_out.cpp)


def main():
    ref, times = song(sys.argv[1])
    log = open(sys.argv[2], 'rb').read()
    ticks = [int.from_bytes(log[i:i + 4], 'big') for i in range(0, len(log) - 4, 5)]
    cap = bytes(log[i + 4] for i in range(0, len(log) - 4, 5))
    # Each start plays the song from the beginning; a stop sends B0 40 00 7B 00 per channel.
    def stop_at(i):
        while i + 5 <= len(cap):
            if cap[i] & 0xf0 == 0xb0 and cap[i + 1:i + 5] == bytes([64, 0, 123, 0]):
                return i
            i += 1
        return -1

    segs, i = [], 0
    while i < len(cap):
        j = stop_at(i)
        seg_end = len(cap) if j < 0 else j
        segs.append((i, seg_end))
        if j < 0:
            break
        i = j
        while i + 5 <= len(cap) and cap[i] & 0xf0 == 0xb0 and cap[i + 1:i + 5] == bytes([64, 0, 123, 0]):
            i += 5
    bad = 0
    for n, (a, b) in enumerate(segs):
        music = cap[a:b]
        ok = ref.startswith(music)
        line = f'play {n + 1}: {len(music)} bytes, {"matches the song" if ok else "DIFFERS"}'
        if not ok:
            k = next(k for k in range(len(music)) if music[k] != ref[k])
            line += f' (byte {k}: got {music[k]:02x}, want {ref[k]:02x})'
            bad = 1
        elif len(music) > 50:
            t0 = ticks[a]
            late = [(ticks[a + k] - t0) * TICK_S - (times[k] - times[0]) for k in range(len(music))]
            span_song = times[len(music) - 1] - times[0]
            span_sent = (ticks[b - 1] - t0) * TICK_S
            line += (f'; {span_song:.1f} s of song sent in {span_sent:.1f} s of ticks, '
                     f'bytes late by {min(late) * 1000:.0f} to {max(late) * 1000:.0f} ms')
        print(line)
    print(f'{len(segs) - 1} stops')
    return bad


sys.exit(main())
