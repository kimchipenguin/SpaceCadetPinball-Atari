#!/usr/bin/env python3
"""Makes DATA/PINBALL.WAV, the music for machines without a MIDI synthesizer.

usage: make_music.py <in> [out.wav] [--soundfont file.sf2]

<in> is a MIDI file (rendered with the macOS synth, or with fluidsynth when
--soundfont is given) or a sound file that macOS's
afconvert reads (WAV, AIFF, MP3, M4A, ...). The result is 8-bit mono at the
game's sound rate, so the Falcon only has to add it to the effects.
"""
import argparse, array, os, random, shutil, subprocess, sys, tempfile, wave

RATE = 12292  # the game's DMA rate

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('input')
    ap.add_argument('output', nargs='?', default='data/PINBALL.WAV')
    ap.add_argument('--soundfont', help='render MIDI with fluidsynth and this SoundFont')
    args = ap.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        source = args.input
        if source.lower().endswith(('.mid', '.midi', '.rmi')):
            source = os.path.join(tmp, 'render.wav')
            if args.soundfont:
                subprocess.run(['fluidsynth', '-ni', '-F', source, '-r', '44100', '-g', '0.8',
                                args.soundfont, args.input], check=True, stdout=subprocess.DEVNULL)
            else:
                renderer = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'render_midi.swift')
                subprocess.run(['swift', renderer, args.input, source], check=True, stderr=subprocess.DEVNULL)
        wide = os.path.join(tmp, 'wide.wav')
        subprocess.run(['afconvert', '-f', 'WAVE', '-d', 'LEI16@%d' % RATE, '-c', '1', '--mix',
                        source, wide], check=True)
        with wave.open(wide) as w:
            samples = array.array('h', w.readframes(w.getnframes()))
    # Cut the silence a renderer leaves at the end (the game loops the file),
    # then use the whole 8-bit range, with dither against the rough quiet parts.
    while samples and abs(samples[-1]) < 64:
        samples.pop()
    peak = max(1, max(abs(s) for s in samples))
    scale = 126.0 / peak
    rnd = random.Random(1)
    out = bytes(min(255, max(0, round(s * scale + rnd.random() - rnd.random()) + 128)) for s in samples)
    with wave.open(args.output, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(1)
        w.setframerate(RATE)
        w.writeframes(out)
    print('%s: %.1f s, %d KB' % (args.output, len(out) / RATE, len(out) // 1024))

if __name__ == '__main__':
    main()
