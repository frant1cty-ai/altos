#!/bin/sh
# install-2.sh : install AltOS 2.0 (the frosted-glass home and lock screens, on top of the flicker fix) over USB:
#   build/bin/altos-term -> /usr/bin/altos-term   (old one kept as .good; an older .good -> .good-prev)
#   os/fonts/*.otf       -> /usr/share/altos/fonts/ (Inter, SIL Open Font License: os/fonts/OFL.txt; root 644)
# Run only with the user's yes; it does NOT reboot. Needs build/bin from tools/mkbins.sh. The running altos-term keeps
# running until the reboot. Touches no partitions, PIN or settings. Without the fonts altos-term falls back to DejaVu.
# Undo: mv /usr/bin/altos-term.good /usr/bin/altos-term and reboot.
set -e; cd "$(dirname "$0")/.."
for f in build/bin/altos-term os/fonts/Inter-Regular.otf os/fonts/OFL.txt; do [ -f $f ] || { echo "missing $f (run tools/mkbins.sh)"; exit 1; }; done
L=$(mktemp -d); cp build/bin/altos-term os/fonts/*.otf os/fonts/OFL.txt $L/; (cd $L && sha256sum * > ../SUMS.$$ && mv ../SUMS.$$ SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS
  mkdir -p /usr/share/altos/fonts; for f in *.otf OFL.txt; do install -o root -g root -m 644 $f /usr/share/altos/fonts/$f.new; mv /usr/share/altos/fonts/$f.new /usr/share/altos/fonts/$f; done
  [ -e /usr/bin/altos-term.good ] && mv /usr/bin/altos-term.good /usr/bin/altos-term.good-prev; cp -p /usr/bin/altos-term /usr/bin/altos-term.good
  install -o root -g root -m 755 altos-term /usr/bin/altos-term.new; mv /usr/bin/altos-term.new /usr/bin/altos-term
  sync; sha256sum /usr/bin/altos-term /usr/share/altos/fonts/*
  echo "Installed. Reboot to see it (/usr/sbin/altos-reboot), then check touch, the PIN pad, the home tiles and the clock."'
