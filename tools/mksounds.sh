#!/bin/sh
# mksounds.sh RINGTONE NOTIFICATION : turn any two sound files (OGG, MP3, WAV...) into os/sounds/ringtone.wav and
# os/sounds/notification.wav, the 16-bit stereo 48 kHz PCM WAV that altos-ring plays (it has no decoder or resampler).
# Needs ffmpeg on the PC. Keep a ringtone under 60 s and a text sound under 5 s (altos-ring cuts them there).
# Then run python3 os/calls/test_ring.py and install with tools/install-sounds.sh.
set -e; cd "$(dirname "$0")/.."
[ $# -eq 2 ] || { echo "usage: $0 RINGTONE NOTIFICATION"; exit 1; }
conv() { ffmpeg -v error -y -i "$1" -map_metadata -1 -fflags +bitexact -flags:a +bitexact -vn -ac 2 -ar 48000 -c:a pcm_s16le "$2"; }
mkdir -p os/sounds; conv "$1" os/sounds/ringtone.wav; conv "$2" os/sounds/notification.wav
ls -l os/sounds/*.wav
