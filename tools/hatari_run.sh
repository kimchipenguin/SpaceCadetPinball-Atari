#!/bin/zsh
# usage: tools/hatari_run.sh <name> <script> [hatari options...]
# Boots a Falcon (68030 + 68882, TOS 4.04, VGA) in Hatari without sound,
# with build/hatari/<name> as drive C: holding PINBALL.PRG and the game data,
# starts the game and plays <script>, one command per line:
#   wait <secs>        sleep (host time; the emulator runs at real speed)
#   shot               screenshot -> build/shots/<name>-<n>.png
#   key <scancode>     press and release a key (hex, e.g. 0x39)
#   down <scancode>    hold a key       up <scancode>   release it
#   debug <cmd> [arg]  Hatari debugger command, output in build/shots/<name>.log
#   pad <bits>         simulated Jaguar pad A (PRG=build/padtest/PINBALL.PRG, make padtest):
#                      1 up 2 down 4 left 8 right 16 pause 32 A 64 B 128 C 256 * 512 #
# SHOW=1 opens a visible Hatari window; SNDEMU=1 emulates sound (silent driver).
# NODATA=1 leaves out the game data files.
# FLAT=1 puts the data files next to PINBALL.PRG (old layout) instead of into DATA.
# MIDILOG=1 logs the MIDI bytes sent (build/shots/<name>-midilog.bin, tools/midicheck.py).
# PROFILE=1 makes the game write PROFILE.TXT (copied to build/shots/<name>-profile.txt).
# AVI=1 records picture + sound silently to build/shots/<name>.avi (SDL dummy audio,
# nothing is heard); tools/avisound.py lists the sounds in it.
P=${0:A:h:h}; name=$1 script=${2:A}; shift 2
TOS=${TOS:?set TOS to a TOS 4.04 ROM image}
hd=$P/build/hatari/$name out=$P/build/shots
mkdir -p $hd $out
cp ${PRG:-$P/build/PINBALL.PRG} $hd/PINBALL.PRG
rm -f ${hd:?}/PINBALL.DAT ${hd:?}/PINBALL.MID(N) ${hd:?}/*.WAV(N)
rm -rf ${hd:?}/DATA
dd=$hd/DATA; [[ -n $FLAT ]] && dd=$hd
mkdir -p $dd
[[ -z $NODATA ]] && cp $P/data/PINBALL.DAT $P/data/PINBALL.MID $P/data/*.WAV $dd/
rm -f $hd/PROFILE.TXT $hd/PROFILE.ON $hd/PINBALL.INI
[[ -n $PROFILE ]] && touch $hd/PROFILE.ON
[[ -n $MIDILOG ]] && touch $hd/MIDILOG.ON || rm -f $hd/MIDILOG.ON $hd/MIDILOG.BIN
[[ -n $INI ]] && cp "$INI" $hd/PINBALL.INI   # start with these settings
sound=(--sound off)
[[ -n $SNDEMU ]] && sound=(--sound 44100)
[[ -n $AVI ]] && sound=(--sound 44100 --avirecord --avi-file /tmp/scp-$name.avi)
fifo=${TMPDIR:-/tmp}/scp-hatari-$name.fifo; rm -f $fifo
home=$P/build/hatari-home; mkdir -p $home
video=dummy; [[ -n $SHOW ]] && video=  # SHOW=1: real Hatari window (as a user sees it)
HOME=$home SDL_VIDEODRIVER=$video SDL_AUDIODRIVER=dummy hatari \
  --configfile /dev/null --machine falcon --cpulevel 3 --fpu 68882 --cpu-exact on \
  --monitor vga --memsize 14 --tos $TOS -d $hd --auto 'C:\PINBALL.PRG' \
  --cmd-fifo $fifo $sound --fast-boot on \
  --confirm-quit off --statusbar off --log-level error "$@" \
  > $out/$name.log 2>&1 &
pid=$!
for i in {1..50}; do [[ -p $fifo ]] && break; sleep 0.2; done
n=0; tmp=$(mktemp -d)
send() { echo "$1" > $fifo; sleep 0.2; }
while read -r cmd a b; do
  case $cmd in
    wait) sleep $a ;;
    shot) n=$((n+1)); send "hatari-debug screenshot $tmp/s.png"; sleep 1
          mv $tmp/s.png $out/$name-$n.png && echo "$out/$name-$n.png" ;;
    debug) send "hatari-debug $a $b" ;;
    key)  send "hatari-event keypress $a" ;;
    pad)  send "hatari-debug w \$3f0 $(( a >> 8 )) $(( a & 255 ))" ;;
    down) send "hatari-event keydown $a" ;;
    up)   send "hatari-event keyup $a" ;;
  esac
done < $script
echo "hatari-debug quit" > $fifo
for i in {1..25}; do kill -0 $pid 2>/dev/null || break; sleep 0.2; done
kill $pid 2>/dev/null; rm -f $fifo
[[ -n $AVI && -f /tmp/scp-$name.avi ]] && mv /tmp/scp-$name.avi $out/$name.avi
[[ -f $hd/MIDILOG.BIN ]] && cp $hd/MIDILOG.BIN $out/$name-midilog.bin
[[ -f $hd/PROFILE.TXT ]] && cp $hd/PROFILE.TXT $out/$name-profile.txt && cat $out/$name-profile.txt
exit 0
