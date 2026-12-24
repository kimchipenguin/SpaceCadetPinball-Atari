#!/usr/bin/env python3
"""Writes dist/README.TXT (40 columns, CR+LF) and dist/readme.rtf from DOC below."""
import textwrap

TITLE = 'Space Cadet Pinball'
DOC = [
    ('p', 'A port of 3D Pinball for Windows - Space Cadet to the Atari Falcon, '
          'based on the decompiled source code by k4zmu2a.'),
    ('h', 'Requirements'),
    ('l', ['Falcon 030 with a 68881/68882 FPU (CT60/CT63 untested)',
           'VGA or RGB/TV colour monitor',
           'ARAnyM: screen in 16 or 32-bit colour, at least 640x480, start the game from the desktop',
           'Hatari: turn on "Cycle exact" in the CPU settings, or the game runs about 4 times slower',
           '8 MB RAM, or 4 MB with TT-RAM (4 MB alone is not enough)',
           'The game files of 3D Pinball for Windows: copy PINBALL.DAT, PINBALL.MID and all '
           'SOUND*.WAV files into the DATA folder next to PINBALL.PRG. They are not included. '
           '(The folder of PINBALL.PRG itself works too.)',
           'For the music: a sound file DATA\\PINBALL.WAV, or a General MIDI synthesizer on the '
           'MIDI Out port']),
    ('h', 'Controls'),
    ('s', 'Table'),
    ('k', [('Z', 'left flipper'), ('/ or -', 'right flipper'), ('Shift', 'left / right flipper'), ('Down', 'plunger (hold, release)'),
           ('Alternate', 'nudge left (or X)'), ('Caps Lock', 'nudge right (or .)'),
           ('Space', 'nudge up (or Up)')]),
    ('s', 'Game'),
    ('k', [('F2', 'new game'), ('P or F3', 'pause'), ('F4', 'window/full screen (ARAnyM)'),
           ('F5', 'sound on/off'), ('F6', 'music on/off'),
           ('F7', 'high scores'), ('F8', 'options'),
           ('Control+Q', 'quit')]),
    ('s', 'Jaguar pad (either port)'),
    ('k', [('D-pad', 'left flipper'), ('B', 'right flipper'), ('C', 'plunger (hold, release)'),
           ('A', 'nudge (tap it: holding tilts)'), ('Pause', 'pause'), ('* and #', 'new game')]),
    ('p', 'In the options, the cursor keys choose and change: number of players, sound, '
          'stereo sound, music, where the music comes from and physics updates per second (120 as in the original, or 60). '
          'Esc closes the options.'),
    ('s', 'Music'),
    ('p', 'Music is off at first: turn it on with F6.'),
    ('p', 'Without a synthesizer, put a recording of PINBALL.MID into the DATA folder as '
          'PINBALL.WAV (make it on any computer with a MIDI player or converter; it is not '
          'included). The game plays it with the sound effects, in a loop.'),
    ('p', 'PCM WAV, 8 or 16 bit, mono or stereo. 8-bit mono at 12292 Hz is best: it is small '
          'and takes the least time. It plays in 8 bits at 12292 Hz whatever the file is.'),
    ('p', 'Without PINBALL.WAV the music goes out of the MIDI port to a synthesizer. If you '
          'have both, "Music from" in the options (F8) chooses File or MIDI.'),
    ('p', 'Under ARAnyM the game runs in a window. It stands still while another window is on top. '
          'F4 switches to the whole screen and back. The window can be iconified; the game '
          'waits meanwhile.'),
    ('p', 'The window has a menu bar: Game (new game, launch ball, pause, high scores, demo, '
          'quit), Options (full screen, players, sounds, music, music on the MIDI port, player '
          'controls) and Help.'),
    ('p', 'Player Controls changes the keys of the flippers, the nudges and the plunger: click '
          'a key, then press the new one.'),
    ('p', 'The settings and high scores are kept in PINBALL.INI.'),
    ('h', 'Additions'),
    ('l', ['Control+Q quits, P pauses.', 'Jaguar pad control.', 'Music from a sound file.']),
    ('h', 'Differences'),
    ('l', ['MIDI music needs an external synthesizer.',
           'No mouse or joystick control (Jaguar pad only).',
           'Fewer options: no scaling or language settings.']),
]

def txt():
    out = [TITLE, '']
    def wrap(t, ind='', sub=''):
        out.extend(textwrap.wrap(t, 40, initial_indent=ind, subsequent_indent=sub))
    for kind, v in DOC:
        if kind == 'p':
            wrap(v); out.append('')
        elif kind == 'h':
            out.extend([v.upper(), ''])
        elif kind == 's':
            out.append(v + ':')
        elif kind == 'l':
            for item in v:
                wrap(item, '- ', '  ')
            out.append('')
        elif kind == 'k':
            for key, what in v:
                wrap(what, f'{key:<11}', ' ' * 11)
            out.append('')
    while out[-1] == '':
        out.pop()
    assert all(len(l) <= 40 for l in out)
    return '\r\n'.join(out) + '\r\n'

def esc(t):
    return t.replace('\\', '\\\\').replace('{', '\\{').replace('}', '\\}')

def rtf():
    r = [r'{\rtf1\ansi\deff0{\fonttbl{\f0\fswiss Helvetica;}}\f0\fs24',
         r'{\b\fs36 ' + esc(TITLE) + r'}\par\par']
    for kind, v in DOC:
        if kind == 'p':
            r.append(esc(v) + r'\par\par')
        elif kind == 'h':
            r.append(r'{\b\fs32 ' + esc(v) + r'}\par\par')
        elif kind == 's':
            r.append(r'{\b ' + esc(v) + r'}\par')
        elif kind == 'l':
            for item in v:
                r.append(r'\bullet  ' + esc(item) + r'\par')
            r.append(r'\par')
        elif kind == 'k':
            for key, what in v:
                r.append(esc(key) + r'\tab ' + esc(what) + r'\par')
            r.append(r'\par')
    r.append('}')
    return '\n'.join(r)

open('dist/README.TXT', 'w', newline='').write(txt())
open('dist/readme.rtf', 'w').write(rtf())
