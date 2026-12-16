#!/bin/sh
# install-update.sh : the Dec 16 evening update on top of install-release.sh, over USB. Run only with the user's yes; it does
# NOT reboot (altos-term, altos-phoned and the jail paths need one).
#   1. tools/install-maps.sh: altos-term (call screens + keypad, Texts picture channel, Maps), the /opt/altos-maps tile jail,
#      /usr/sbin/altos-gps
#   2. build/bin/altos-phoned -> /usr/sbin/altos-phoned (DTMF key tones in a call)
#      build/bin/altos-texts  -> /usr/bin/altos-texts   (Texts and Contacts draw their own AltOS 2.0 screens)
# Each replaced program is kept as .good (the one before as .good-prev). Touches no partitions, PIN or settings.
# Undo: move the .good files back and reboot.
set -e; cd "$(dirname "$0")/.."
for f in build/bin/altos-term build/bin/altos-maptiles build/bin/altos-gps build/bin/altos-phoned build/bin/altos-texts; do
  [ -f $f ] || { echo "missing $f (run tools/mkbins.sh)"; exit 1; }; file $f | grep -q aarch64 || { echo "$f is not an aarch64 build"; exit 1; }; done
sh tools/ssh.sh '[ -e /usr/bin/altos-term.good ] && mv /usr/bin/altos-term.good /usr/bin/altos-term.good-prev; true'
sh tools/install-maps.sh
L=$(mktemp -d); cp build/bin/altos-phoned build/bin/altos-texts $L/; (cd $L && sha256sum * > ../SUMS.$$ && mv ../SUMS.$$ SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS
  put() { [ -e "$2.good" ] && mv "$2.good" "$2.good-prev"; [ -e "$2" ] && cp -p "$2" "$2.good"; install -o root -g root -m 755 "$1" "$2.new"; mv "$2.new" "$2"; }
  put altos-phoned /usr/sbin/altos-phoned; put altos-texts /usr/bin/altos-texts
  sync; sha256sum /usr/bin/altos-term /usr/sbin/altos-phoned /usr/bin/altos-texts /usr/sbin/altos-gps /opt/altos-maps/altos-maptiles
  echo "Installed. Reboot (/usr/sbin/altos-reboot), then check touch, phone list, the PIN pad, home, Texts and Maps."'
