#!/bin/sh
# install-sounds.sh : the user's own ringtone and text sound, over USB:
#   build/bin/altos-ring        -> /opt/altos-audio/altos-ring     (plays the files; old one kept as .good)
#   os/sounds/ringtone.wav      -> /usr/share/altos/sounds/ringtone.wav       (incoming calls, looped)
#   os/sounds/notification.wav  -> /usr/share/altos/sounds/notification.wav   (new texts, once)
# Run only with the user's yes. No reboot needed: altos-phoned and altos-term start altos-ring afresh for every ring and
# text. Plays nothing, touches no partitions, PIN or settings. Undo: move altos-ring.good back (the old one ignores the files).
set -e; cd "$(dirname "$0")/.."
for f in build/bin/altos-ring os/sounds/ringtone.wav os/sounds/notification.wav; do [ -f $f ] || { echo "missing $f (run tools/mkbins.sh)"; exit 1; }; done
file build/bin/altos-ring | grep -q aarch64 || { echo "build/bin/altos-ring is not an aarch64 build"; exit 1; }
L=$(mktemp -d); cp build/bin/altos-ring os/sounds/ringtone.wav os/sounds/notification.wav $L/; (cd $L && sha256sum * > ../SUMS.$$ && mv ../SUMS.$$ SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS
  [ -x /opt/altos-audio/altos-ring ] || { echo "/opt/altos-audio/altos-ring not found: is call audio installed?"; exit 1; }
  mkdir -p /usr/share/altos/sounds; for f in ringtone.wav notification.wav; do install -o root -g root -m 644 $f /usr/share/altos/sounds/$f.new; mv /usr/share/altos/sounds/$f.new /usr/share/altos/sounds/$f; done
  [ -e /opt/altos-audio/altos-ring.good ] && mv /opt/altos-audio/altos-ring.good /opt/altos-audio/altos-ring.good-prev; cp -p /opt/altos-audio/altos-ring /opt/altos-audio/altos-ring.good
  install -o root -g root -m 755 altos-ring /opt/altos-audio/altos-ring.new; mv /opt/altos-audio/altos-ring.new /opt/altos-audio/altos-ring
  sync; sha256sum /opt/altos-audio/altos-ring /usr/share/altos/sounds/*
  echo "Installed. The next call rings with the new ringtone and the next text plays the new sound (Ring mode)."'
