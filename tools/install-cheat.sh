#!/bin/sh
# install-cheat.sh : install the altos-term with the Cheat sheet tile (in place of Wi-Fi, which stays in Settings) and the
# cheat sheet it shows (CHEATSHEET.md -> /usr/share/altos/cheatsheet.md, read-only, root 644) over USB.
# Run only with the user's yes; it does NOT reboot. Needs build/bin/altos-term from tools/mkbins.sh.
# Replaces /usr/bin/altos-term (kept as .good; an older .good is moved to .good-12h). The running altos-term keeps running
# until the reboot. Touches no partitions, PIN or settings. Undo: move altos-term.good back. To update only the text later,
# copy a new CHEATSHEET.md to /usr/share/altos/cheatsheet.md: it is read each time the tile is tapped.
set -e; cd "$(dirname "$0")/.."
for f in build/bin/altos-term CHEATSHEET.md; do [ -f $f ] || { echo "missing $f (run tools/mkbins.sh)"; exit 1; }; done
L=$(mktemp -d); cp build/bin/altos-term $L/; cp CHEATSHEET.md $L/cheatsheet.md; (cd $L && sha256sum * > ../SUMS.$$ && mv ../SUMS.$$ SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS
  mkdir -p /usr/share/altos; install -o root -g root -m 644 cheatsheet.md /usr/share/altos/cheatsheet.md.new; mv /usr/share/altos/cheatsheet.md.new /usr/share/altos/cheatsheet.md
  [ -e /usr/bin/altos-term.good ] && mv /usr/bin/altos-term.good /usr/bin/altos-term.good-12h; cp -p /usr/bin/altos-term /usr/bin/altos-term.good
  install -o root -g root -m 755 altos-term /usr/bin/altos-term.new; mv /usr/bin/altos-term.new /usr/bin/altos-term
  sync; sha256sum /usr/bin/altos-term /usr/share/altos/cheatsheet.md
  echo "Installed. Reboot to see it (/usr/sbin/altos-reboot), then check touch, the Cheat sheet tile and Settings > Wi-Fi."'
