#!/bin/sh
# install-release.sh : the Dec 16 release on top of the AltOS 2.0 install (install-all.sh), over USB:
#   build/bin/altos-term        -> /usr/bin/altos-term          (copy and paste, faster cheat-sheet scrolling; old one kept as .good)
#   build/bin/altos-ring        -> /opt/altos-audio/altos-ring  (the user's ringtone and text sound; old one kept as .good)
#   os/sounds/ringtone.wav, notification.wav -> /usr/share/altos/sounds/ (mode 644)
# altos-phoned, altos-callaudio and the fonts are unchanged since install-all.sh. Run only with the user's yes; it does NOT
# reboot (altos-term needs one). Touches no partitions, PIN or settings. Undo: move the .good files back and reboot.
set -e; cd "$(dirname "$0")/.."
for f in build/bin/altos-term build/bin/altos-ring os/sounds/ringtone.wav os/sounds/notification.wav; do [ -f $f ] || { echo "missing $f (run tools/mkbins.sh)"; exit 1; }; done
for f in build/bin/altos-term build/bin/altos-ring; do file $f | grep -q aarch64 || { echo "$f is not an aarch64 build"; exit 1; }; done
L=$(mktemp -d); cp build/bin/altos-term build/bin/altos-ring os/sounds/ringtone.wav os/sounds/notification.wav $L/; (cd $L && sha256sum * > ../SUMS.$$ && mv ../SUMS.$$ SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS
  [ -x /opt/altos-audio/altos-ring ] || { echo "/opt/altos-audio/altos-ring not found"; exit 1; }
  mkdir -p /usr/share/altos/sounds; for f in ringtone.wav notification.wav; do install -o root -g root -m 644 $f /usr/share/altos/sounds/$f.new; mv /usr/share/altos/sounds/$f.new /usr/share/altos/sounds/$f; done
  [ -e /usr/bin/altos-term.good ] && mv /usr/bin/altos-term.good /usr/bin/altos-term.good-prev; cp -p /usr/bin/altos-term /usr/bin/altos-term.good
  install -o root -g root -m 755 altos-term /usr/bin/altos-term.new; mv /usr/bin/altos-term.new /usr/bin/altos-term
  [ -e /opt/altos-audio/altos-ring.good ] && mv /opt/altos-audio/altos-ring.good /opt/altos-audio/altos-ring.good-prev; cp -p /opt/altos-audio/altos-ring /opt/altos-audio/altos-ring.good
  install -o root -g root -m 755 altos-ring /opt/altos-audio/altos-ring.new; mv /opt/altos-audio/altos-ring.new /opt/altos-audio/altos-ring
  sync; sha256sum /usr/bin/altos-term /opt/altos-audio/altos-ring /usr/share/altos/sounds/*
  echo "Installed. Reboot (/usr/sbin/altos-reboot), then check touch, phone list, the PIN pad and home."'
