#!/bin/sh
# install-signal.sh : install the signal meters and the Cheat sheet tile together over USB:
#   build/bin/altos-term   -> /usr/bin/altos-term   (meters in the bar + Cheat sheet tile; old one kept as .good, an older .good -> .good-12h)
#   build/bin/altos-phoned -> /usr/sbin/altos-phoned (reports the cell signal; old one kept as .good)
#   CHEATSHEET.md          -> /usr/share/altos/cheatsheet.md (root 644)
# Run only with the user's yes; it does NOT reboot. Needs build/bin from tools/mkbins.sh. The running programs keep running
# until the reboot. Touches no partitions, PIN or settings. Undo: move the .good files back and reboot.
set -e; cd "$(dirname "$0")/.."
for f in build/bin/altos-term build/bin/altos-phoned CHEATSHEET.md; do [ -f $f ] || { echo "missing $f (run tools/mkbins.sh)"; exit 1; }; done
L=$(mktemp -d); cp build/bin/altos-term build/bin/altos-phoned $L/; cp CHEATSHEET.md $L/cheatsheet.md; (cd $L && sha256sum * > ../SUMS.$$ && mv ../SUMS.$$ SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS
  mkdir -p /usr/share/altos; install -o root -g root -m 644 cheatsheet.md /usr/share/altos/cheatsheet.md.new; mv /usr/share/altos/cheatsheet.md.new /usr/share/altos/cheatsheet.md
  [ -e /usr/bin/altos-term.good ] && mv /usr/bin/altos-term.good /usr/bin/altos-term.good-12h; cp -p /usr/bin/altos-term /usr/bin/altos-term.good
  install -o root -g root -m 755 altos-term /usr/bin/altos-term.new; mv /usr/bin/altos-term.new /usr/bin/altos-term
  cp -p /usr/sbin/altos-phoned /usr/sbin/altos-phoned.good
  install -o root -g root -m 755 altos-phoned /usr/sbin/altos-phoned.new; mv /usr/sbin/altos-phoned.new /usr/sbin/altos-phoned
  sync; sha256sum /usr/bin/altos-term /usr/sbin/altos-phoned /usr/share/altos/cheatsheet.md
  echo "Installed. Reboot to see it (/usr/sbin/altos-reboot), then check touch, phone list (an S line), the bar meters and the Cheat sheet tile."'
