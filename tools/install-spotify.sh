#!/bin/sh
# install-spotify.sh : put Spotify on the phone over USB. Run only with the user's yes; it does NOT reboot.
# Needs: build/altos-spotify.tgz (tools/mkspotify.sh) and build/bin/altos-term, altos-jail (tools/mkbins.sh).
# Installs /opt/altos-spotify, /usr/bin/altos-spotify, /usr/bin/altos-term and /usr/sbin/altos-jail. The old altos-term
# and altos-jail are kept as .good. Nothing is deleted: anything replaced is moved aside. Touches no partitions.
set -e; cd "$(dirname "$0")/.."
for f in build/altos-spotify.tgz build/bin/altos-term build/bin/altos-jail os/spotify/altos-spotify; do [ -f $f ] || { echo "missing $f"; exit 1; }; done
L=$(mktemp -d); cp build/altos-spotify.tgz build/bin/altos-term build/bin/altos-jail os/spotify/altos-spotify $L/
(cd $L && sha256sum altos-spotify.tgz altos-term altos-jail altos-spotify > SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS
  sh -n altos-spotify
  T=$(date +%Y%m%d-%H%M%S)
  [ -e /opt/altos-spotify ] && mv /opt/altos-spotify /opt/altos-spotify.old-$T
  mkdir /opt/altos-spotify.new && tar -xpzf altos-spotify.tgz -C /opt/altos-spotify.new && mv /opt/altos-spotify.new /opt/altos-spotify
  cp /usr/bin/altos-term /usr/bin/altos-term.good; install -m 755 altos-term /usr/bin/altos-term.new; mv /usr/bin/altos-term.new /usr/bin/altos-term
  cp /usr/sbin/altos-jail /usr/sbin/altos-jail.good; install -m 755 altos-jail /usr/sbin/altos-jail.new; mv /usr/sbin/altos-jail.new /usr/sbin/altos-jail
  install -m 755 altos-spotify /usr/bin/altos-spotify.new; mv /usr/bin/altos-spotify.new /usr/bin/altos-spotify
  sync; ls -ld /opt/altos-spotify /opt/altos-spotify/home/music; ls -l /usr/bin/altos-term /usr/bin/altos-term.good /usr/sbin/altos-jail /usr/bin/altos-spotify
  echo "Installed. The new home screen appears after a reboot (/usr/sbin/altos-reboot)."'
