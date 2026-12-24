# 3D Pinball - Space Cadet for Atari Falcon

This is a port of 3D Pinball - Space Cadet for Atari Falcon, a game originally bundled with Microsoft Windows 95 to XP. You may also know this game as one of the tables of Full Tilt! Pinball.

Space Cadet was never released as open source, but it was decompiled/reverse-engineered by [k4zmu2a/SpaceCadetPinball](https://github.com/k4zmu2a/SpaceCadetPinball)
(commit cb9b7b8, MIT licence). This port doesn't use SDL, it's a standard GEM application that either runs in a window (no Falcon) or fullscreen.

Control the pinball with the keyboard or Jaguar pad, the keys can be reconfigured. The original game used a MIDI file for the background music, this is supported by the Atari version as well. Alternatively, you can put an audio file PINBALL.WAV in the DATA folder and it will be used as background music.

## Game data

The game data is not included. Copy `PINBALL.DAT`, `PINBALL.MID` and the
`SOUND*.WAV` files of your own Windows copy into a `DATA` folder next to `PINBALL.PRG`.
The game looks in `DATA\` first, then in the current folder. PINBALL.INI stays next to the program.

## How to play

| Key | Action |
| --- | --- |
| Z | left flipper |
| / or - | right flipper |
| left / right Shift | left / right flipper |
| Down | plunger |
| Alternate / Caps Lock / Space | nudge left / right / up |
| X / . / Up | the same nudges (the 1.0 keys) |
| F2 | new game |
| P or F3 | pause |
| F5 | sound on/off |
| F7 | high scores |
| F8 | options (players, sound, stereo, updates per second) |
| Control+Q | quit |

| Jagpad (either port) | Action |
| --- | --- |
| direction pad | left flipper |
| B | right flipper |
| C | plunger |
| A | nudge up (a tap; holding over ~0.25 s tilts, as with the keys) |
| Pause | pause |
| * and # together | new game |

Keys can be changed in `PINBALL.INI` (Atari scancodes in decimal). The pad is the
third ("controller") slot of each action there: type 3, input = PlatPad number from
`src/plat.h` (1 direction pad, 2 A, 3 B, 4 C, 5 Pause, 6 * and #). Older INI files get
the pad slots filled in. Pads are read on a Falcon or STE (`_MCH`), not on ARAnyM or a
Mega STE; both ports count, matrix decoding as in the Joust pad patch
(`atari/plat_atari.cpp`, ReadPads).

## Additions

* P pauses (as well as F3).
* - is a second right flipper key (scancode 0x0C; on German keyboards the - key is
  0x35, the / key of the US layout, so both work there anyway). Older PINBALL.INI
  files get it in their empty second slot.

## Source notes

| Folder | Content |
| --- | --- |
| `src.orig/` | upstream sources, untouched (reference) |
| `src/` | the game: upstream sources minus SDL, ImGui and the debug overlays, plus the port files below |
| `atari/` | Falcon platform layer |
| `host/` | headless platform layer for the Mac test build |
| `tools/` | test tools (reference harness, c2p checks, Hatari rig, sound matcher) |
| `test/` | key scripts for the host build and Hatari |
| `data/` | the Windows game files, for tests only (not distributed) |

New files in `src/`:

* `plat.h` – the platform interface: screen (8-bit indexed, dirty rectangles), palette,
  VBL timing, key events, 8-channel sample mixer, base path.
* `port.h` / `port.cpp` – SDL type stand-ins, little-endian readers (`le16`, `le32`,
  `le_value`), and `port_rand`, a fixed LCG so the host build and the reference
  harness draw the same random numbers.
* `ui.h` / `ui.cpp` – the dialogs that ImGui drew: high scores with
  name entry, options, message box. They are drawn into the game's own 8-bit screen
  with the game's message font.
* `pbmsgft.cpp` – the PB_MSGFT message font as a byte array (generated).

Changed upstream files (each change is marked `Port:`):

* `gdrv`, `zdrv`, `render`: bitmaps stay 8-bit indexed (the original converts them to
  32-bit RGBA textures). Drawing marks dirty rectangles; `render::PresentVScreen` hands
  them to the platform layer; a nudge only tells it the new shift (`plat_set_shift`).
  Transparent palette entries (RGBA all zero) are mapped to index 0.
* `partman`, `GroupData`, `loader`: all .DAT fields are read as little-endian
  (headers, z-maps, short/float arrays, bitmap streams). `record_labeled` uses a name
  index (the original searches all groups for each lookup, which cost seconds on the Falcon).
* `Sound.cpp`: WAV loader of its own (8-bit samples are read straight into memory),
  channels on `plat_sound_*`, same pan/volume rules as the original.
* `midi.cpp`: the original's control logic on `plat_music_*` (MIDI port, see below).
* `options`, `winmain`, `high_score`, `pb`: Atari scancodes as default keys,
  `PINBALL.INI` in the program folder, new main loop, ImGui parts replaced by `ui`.
* `translations`: English only.

## Build

Needs the MiNT cross compiler (`/opt/cross-mint`, GCC 15, `-m68020-60` multilib).

    make -f Makefile.atari          # build/PINBALL.PRG
    make -f Makefile.atari dist     # dist/ with PINBALL.PRG, the manuals and DATA/ (game data)

`dist/` then holds Microsoft's data files too: keep it for own use, and pass on
only PINBALL.PRG and the manuals, not DATA/.

Test builds on the Mac (clang, Homebrew SDL2 only for the reference):

    make -f Makefile.host           # build/pinball_host, headless port
    make -f Makefile.ref            # build/pinball_ref, upstream + scripted main loop

## How it works

* **Screen**: Falcon 8-bitplane mode, 640x480 on VGA, 768x480 overscan on RGB/TV.
  The 600x416 game picture is centred. The game draws into its own 8-bit chunky
  buffer; changed rectangles are converted to bitplanes with `c2p_row.S` (two 8x8 bit
  transposes and a byte merge, 232-byte loop that fits the 68030 instruction cache,
  ~34 µs per 16 pixels in Hatari). Groups at the edges of the game picture go
  through a gather buffer.
* **Jaguar pad**: `make -f Makefile.atari padtest` builds a variant that simulates pad A
  from the word at $3F0 (same decoding); `test/pad.script` (`PRG=build/padtest/PINBALL.PRG
  tools/hatari_run.sh pad test/pad.script`, command `pad <bits>`) checks C launch, D-pad
  and B flippers, A nudge (tilts: each rig command takes ~0.2 s), Pause on/off and * + #
  new game. PROFILE.TXT says whether pads are read and which bits were seen; the normal
  build in Hatari without a pad sees none. No real pad tested.
* **Float precision**: built with `-fexcess-precision=standard`. With results kept in
  the FPU's 80-bit registers the ball could sink into a flipper, which then stayed down
  (found with a log from a real Falcon; regression test `test/stall.cpp`).
* **Nudge**: the table is not redrawn (that took about half a second). Each screen
  line has a spare 16-pixel group and there are 4 spare rows above and below, all
  black. A nudge moves the shown picture through the screen address
  ($FF8201/03/0D) and the VIDEL fine scroll ($FF8265); the line offset ($FF820E) is
  8 words without fine scroll and 0 with it, because VIDEL then fetches one group
  more per line.
* **ARAnyM** (`vdi_out.cpp`, chosen when the `_MCH` cookie says ARAnyM): with
  fVDI/NVDI ARAnyM shows its NatFeat graphics card, never VIDEL, so the VIDEL picture
  stays invisible. There the game opens a VDI workstation (AES running, so start it
  from the desktop), needs a 15/16/24/32-bit direct-colour screen (`vq_scrninfo`),
  converts changed areas into a buffer in the screen's pixel format and copies them
  with `vro_cpyfm`. A nudge copies the table to its new place (the panel stays).
* **ARAnyM window** (default; F4 switches to the whole screen and back, kept as
  `FullScreen` in PINBALL.INI): a GEM window (title, mover, closer) with a 600x416 work
  area, centred on the desktop. 
* **Memory** (user report, 2026-12-22): a Hatari Falcon with 4 MB showed a corrupt green
  screen or fell back to the desktop. The game keeps about 3.3 MB in the heap
  (profile line "memory: largest free block"; 7021 KB free at start on 8 MB with EmuTOS 512
  -> 3724 KB left); a 4 MB Falcon has about 3 MB free. Now `plat_init` refuses below
  3600 KB free (largest ST-RAM block + largest TT-RAM block, `Mxalloc(-1, 0/1)`; the PRG
  flags 0x7 already put the heap into TT-RAM) with a message, and a `std::bad_alloc` anywhere shows "Out of memory"
  after restoring the screen. The manual says 8 MB. Hatari 14 MB and 8 MB with EmuTOS 512
  run fine; 4 MB ST-RAM + 16 MB TT-RAM (`--ttram 16 --addr24 off`) runs too, the heap then
  sits in TT-RAM.
* **Timing**: the VBL counter (`_frclock`) paces the loop. Each picture advances the
  physics by the time since the last picture, in steps of 1/120 s (or 1/60 s,
  option), at most 4 steps per picture.
* **Keys**: own IKBD handler (`ikbd_hook.S`, XBRA `SCPB`) keeps a held/hit table,
  so short taps between two pictures are not lost.
* **Sound**: DMA playback of an 8 KB looping stereo ring at 12292 Hz. Before each
  picture the mixer fills the ring 1024 bytes ahead of the play pointer; 8 channels,
  8-bit unsigned samples, pan as in the original. Each playing channel is added in a
  loop of its own, silent channels cost nothing.
* **Music** (`atari/midi_out.cpp`, `atari/midi_irq.S`): PINBALL.MID (5 tracks, 4 MIDI
  channels, 8.8 min, loops) becomes a compact stream at load time: tracks merged, tempo
  map applied, times in Timer A ticks (2497.6 Hz, 400 us), note-offs as note-on velocity
  0, running status. A Timer A interrupt plays it and writes at most one byte per tick to
  the MIDI ACIA (MIDI needs 320 us per byte). Handler, 256-byte ring and stream are in
  global memory (MiNT).
* **Music file** (`plat_stream_*` in `plat_atari.cpp`): DATA/PINBALL.WAV is read in
  pieces of 2048 frames into a 16384-frame ring of 8-bit stereo and mixed with the effects
  at the DMA rate (a plain copy while no effect plays). It takes precedence over MIDI
  unless "Music on MIDI Port" is set.
* **ARAnyM menu bar**: the full-screen mode used to paint over the menu bar, which the
  AES does not redraw (it is no window): the bar stayed black after quitting. The game
  now never draws above the desktop's work area. The ARAnyM rig cannot check exits:
  ARAnyM in a background window seems throttled by macOS, and killing it loses MiNT's
  unwritten files. `-DTEST_QUIT` builds quit by themselves after 25 s.
* **Exit**: waits until all keys are released, removes the handler, flushes the key
  buffer, restores screen mode, palette and key click.


## Tests

* **Host vs reference**: `test/basic.txt` (plunger, flippers, nudge, pause) runs in the
  host build and in the upstream code with the scripted main loop. 188 picture dumps:
  187 byte-identical, frame 510 differs only by the nudge shift, which the original
  applies after its dump. So physics, drawing, the little-endian readers and the font
  path match the original.
* **c2p**: `tools/c2p_test.cpp` (C version) and `tools/c2p_asm_model.cpp` (exact model
  of `c2p_row.S`) against a naive conversion, 100000 random cases each.
* **Hatari Falcon** (`tools/hatari_run.sh`, 68030 + 68882, `--cpu-exact on`, TOS 4.04,
  VGA): boot, play, Control+Q exit; screenshots in `build/shots/`.
  `PROFILE=1` writes PROFILE.TXT, `AVI=1` records sound, `NODATA=1` checks the
  missing-data message. The data goes into `DATA\`; `FLAT=1` puts it next to the
  program (old layout). Both layouts checked: table, samples and music load.
* **Nudge**: `test/nudge.script` in Hatari, checked with `tools/nudgecheck.py`: X moves
  the table 2 pixels right and 1 up, "." 2 left and 1 up, Up 1 up; the panel stays
  pixel for pixel where it was; no full redraws. The fine scroll is not tested on a
  real Falcon yet.
* **Music**: Hatari 2.6.1 on macOS writes nothing to `--midi-out` files, so the game
  logs itself: `MIDILOG=1` (file MIDILOG.ON) makes the handler note each byte with its
  tick, written to MIDILOG.BIN at exit; `tools/midicheck.py data/PINBALL.MID log` rebuilds
  the expected bytes from the MID file. `test/music.script` with `INI=` holding
  `Music=1`: both plays (before and after a pause) match the song byte for byte, 15.3 s
  of song in 15.3 s of ticks; median delay 0.4 ms, the setup burst at the song start up
  to 30 ms. Same result under FreeMiNT + MyAES (build/mint). Not heard on a real synth.
* **Sound**: `tools/matchsound.py` matches the recorded Hatari sound against the WAV
  files (plunger sound SOUND1.WAV found at correlation 0.92).
* **Dialogs**: `test/ui.txt` in the host build: pause, options, high scores.
* **ARAnyM** (MacAranym 1.1.0, FreeMiNT 1.19 + MyAES + fVDI 1024x768 32-bit, game
  started through MyAES `autorun.cnf` in a copy of the test image in `build/aranym/`):
  the window opens centred with title and closer, table and panel drawn.
* **Speed**: `test/busy.script` (plunger, eight flipper pairs) with `PROFILE=1`, at
  16 MHz and with `--cpuclock 32`.

Hatari measurements (`test/busy.script`, 120 updates per second, `--cpu-exact on`):

| | 16 MHz | 32 MHz CPU |
| --- | --- | --- |
| loading | 7.2 s | |
| physics step (1/120 s) | 2.2 ms | 1.0 ms |
| sprites (`render::update`) per picture | 3.3 ms | 1.6 ms |
| screen + sound per picture | 4.5 ms | 2.4 ms |
| pictures per second | 51 | 58 |
| game speed | 98 % | 99 % |

Before the sprite and mixer changes the 16 MHz Falcon managed 43 pictures per second
at 85 % game speed; before the dirty-list and time-cap changes 51 pictures at 93 %.

Game speed is the game time that passed against the VBL time (PROFILE.TXT "game
speed"). Game time follows the VBLs, so slow pictures only cost game time when the
per-picture cap cuts them. What cost it at 16 MHz:


## State

Playable in Hatari with sound. Open items:

* Not tested on real hardware or CT60, nor on an RGB/TV monitor. CT60 with a graphics card would need the VDI path too
  (only chosen for ARAnyM now).
* A 16 MHz Falcon runs at 98 % game speed with about 50 pictures per second; light
  shows still take 4-6 VBLs per picture (choppy, but no game time lost).
* Hatari with "cycle exact" off (`--cpu-exact off`, bCycleExactCpu = FALSE) runs the game about 4x slower in
  emulated time (loading 13 s instead of 3.6 s at 32 MHz, ~1.5 VBLs per picture), so it looks slow and the sound
  stutters. Keys and Control+Q still work. The manual tells users to turn it on.
* Under FreeMiNT + MyAES the game takes the AES screen lock (wind_update BEG_UPDATE/BEG_MCTRL) while it runs, so
  other programs cannot draw into its screen.
* Possible later: 68030 build without FPU (soft float or fixed point), joystick.
