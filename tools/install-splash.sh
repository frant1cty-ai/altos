#!/bin/sh
# install-splash.sh : install the boot animation (altos-splash, started once per boot by altos-ui) and the altos-term with
# the logo (status bar on home and the lock screen, Settings, the power-off screen) over USB.
# Run only with the user's yes; it does NOT reboot. Needs build/bin/ from tools/mkbins.sh.
# Replaces /usr/bin/altos-term and the startup script /usr/bin/altos-ui (each kept as .good; an older .good is moved to
# .good-clock), adds /usr/bin/altos-splash. The running altos-term keeps running until the reboot. Touches no partitions,
# PIN or settings. Off switch afterwards: touch /etc/altos/no-splash. Undo: move the .good files back.
set -e; cd "$(dirname "$0")/.."
F="build/bin/altos-term build/bin/altos-splash os/altos-ui"
for f in $F; do [ -f $f ] || { echo "missing $f (run tools/mkbins.sh)"; exit 1; }; done
L=$(mktemp -d); cp $F $L/; (cd $L && sha256sum * > ../SUMS.$$ && mv ../SUMS.$$ SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS; sh -n altos-ui
  for f in DejaVuSansMono.ttf DejaVuSans-Bold.ttf DejaVuSans.ttf; do [ -f /usr/share/fonts/dejavu/$f ] || { echo "missing font $f"; exit 1; }; done
  put() { if [ -e "$2" ]; then [ -e "$2.good" ] && mv "$2.good" "$2.good-clock"; cp -p "$2" "$2.good"; fi; install -o root -g root -m 755 "$1" "$2.new"; mv "$2.new" "$2"; } # put SRC DEST
  put altos-splash /usr/bin/altos-splash; put altos-term /usr/bin/altos-term; put altos-ui /usr/bin/altos-ui
  sync; sha256sum /usr/bin/altos-splash /usr/bin/altos-term /usr/bin/altos-ui
  echo "Installed. Reboot to see it (/usr/sbin/altos-reboot), then check touch and Settings."'
