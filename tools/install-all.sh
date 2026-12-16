#!/bin/sh
# install-all.sh : one install for the flicker fix, AltOS 2.0 and the speakerphone (branch altos-2-all), over USB:
#   build/bin/altos-term     -> /usr/bin/altos-term            (old one kept as .good; an older .good -> .good-prev)
#   build/bin/altos-phoned   -> /usr/sbin/altos-phoned         (SPEAKER; old one kept as .good)
#   os/calls/altos-callaudio -> /opt/altos-audio/altos-callaudio (speaker route; old one kept as .good)
#   os/fonts/*.otf, OFL.txt  -> /usr/share/altos/fonts/         (Inter for the home and lock screens)
# Run only with the user's yes; it does NOT reboot. Needs build/bin from tools/mkbins.sh. The running programs keep running
# until the reboot. Touches no partitions, PIN or settings. Undo: move the .good files back and reboot.
set -e; cd "$(dirname "$0")/.."
for f in build/bin/altos-term build/bin/altos-phoned os/calls/altos-callaudio os/fonts/Inter-Regular.otf os/fonts/OFL.txt; do [ -f $f ] || { echo "missing $f (run tools/mkbins.sh)"; exit 1; }; done
sh -n os/calls/altos-callaudio
L=$(mktemp -d); cp build/bin/altos-term build/bin/altos-phoned os/calls/altos-callaudio os/fonts/*.otf os/fonts/OFL.txt $L/; (cd $L && sha256sum * > ../SUMS.$$ && mv ../SUMS.$$ SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS
  mkdir -p /usr/share/altos/fonts; for f in *.otf OFL.txt; do install -o root -g root -m 644 $f /usr/share/altos/fonts/$f.new; mv /usr/share/altos/fonts/$f.new /usr/share/altos/fonts/$f; done
  [ -e /usr/bin/altos-term.good ] && mv /usr/bin/altos-term.good /usr/bin/altos-term.good-prev; cp -p /usr/bin/altos-term /usr/bin/altos-term.good
  install -o root -g root -m 755 altos-term /usr/bin/altos-term.new; mv /usr/bin/altos-term.new /usr/bin/altos-term
  cp -p /usr/sbin/altos-phoned /usr/sbin/altos-phoned.good
  install -o root -g root -m 755 altos-phoned /usr/sbin/altos-phoned.new; mv /usr/sbin/altos-phoned.new /usr/sbin/altos-phoned
  cp -p /opt/altos-audio/altos-callaudio /opt/altos-audio/altos-callaudio.good
  install -o root -g root -m 755 altos-callaudio /opt/altos-audio/altos-callaudio.new; mv /opt/altos-audio/altos-callaudio.new /opt/altos-audio/altos-callaudio
  sync; sha256sum /usr/bin/altos-term /usr/sbin/altos-phoned /opt/altos-audio/altos-callaudio /usr/share/altos/fonts/*
  echo "Installed. Reboot (/usr/sbin/altos-reboot), then check touch, phone list, the PIN pad, home and the call screen."'
