3D Pinball - Space Cadet
========================
This is a port of 3D Pinball - Space 
Cadet for Atari Falcon, a game originally 
bundled with Microsoft Windows 95 to XP. 
You may also know this game as one of the 
tables of Full Tilt! Pinball.


Requirements
------------
- Falcon 030 with a 68881/68882 FPU
  (CT60/CT63 untested)
- VGA or RGB/TV colour monitor
- ARAnyM: screen in 16 or 32-bit colour,
  at least 640x480, start the game from
  the desktop
- Hatari: turn on "Cycle exact" in the
  CPU settings, or the game runs about 4
  times slower
- 8 MB RAM, or 4 MB with TT-RAM (4 MB
  alone is not enough)
- The game files of 3D Pinball for
  Windows: copy PINBALL.DAT, PINBALL.MID
  and all SOUND*.WAV files into the DATA
  folder next to PINBALL.PRG. They are
  not included.
- For the music: a sound file
  DATA\PINBALL.WAV, or a General MIDI
  synthesizer on the MIDI Out port

How to play
-----------

Table:
Z          left flipper
/ or -     right flipper
Shift      left / right flipper
Down       plunger (hold, release)
Alternate  nudge left (or X)
Caps Lock  nudge right (or .)
Space      nudge up (or Up)

Game:
F2         new game
P or F3    pause
F4         window/full screen (ARAnyM)
F5         sound on/off
F6         music on/off
F7         high scores
F8         options
Control+Q  quit

Jaguar pad (either port):
D-pad      left flipper
B          right flipper
C          plunger (hold, release)
A          nudge (tap it: holding tilts)
Pause      pause
* and #    new game

Music:
Music is off at first: turn it on with
F6.

Without a synthesizer, put a recording
of PINBALL.MID into the DATA folder as
PINBALL.WAV. PCM WAV, 8 or 16 bit, mono 
or stereo. 8-bit mono at 12292 Hz is 
best: it is small and takes the least 
time.

Without PINBALL.WAV, the game will
attempt to play the MIDI tune via a
connected MIDI synthesizer.

If you are using ARAnym, the game will
open in a standard window by default.
Switching to another app will automatically
pause the game. Press F4 to switch to
fullscreen.

While in GEM mode, you may use the
window's menu bar to set various options
or start a new game. 

The settings and high scores are stored in
PINBALL.INI.

Credits
-------
Space Cadet was never released as open source,
but it was decompiled/reverse-engineered by 
k4zmu2a github.com/k4zmu2a/SpaceCadetPinball.
The Atari port was done with the help of AI tools.

My GitHub site:
https://github.com/kimchipenguin/

My website:
https://www.mia-jaap.de/