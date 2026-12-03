#!/bin/sh
# install.sh : install Spotify and texts/MMS on the phone over USB. Run only with the user's yes; it does NOT reboot.
# Needs: build/altos-spotify.tgz (tools/mkspotify.sh) and build/bin/* (tools/mkbins.sh).
# Every replaced program is kept as .good, copied as X.new then moved into place (running programs keep their old copy).
# Nothing is deleted: a replaced /opt/altos-spotify is moved aside. Touches no partitions, no startup scripts but altos-data.
set -e; cd "$(dirname "$0")/.."
F="build/altos-spotify.tgz os/spotify/altos-spotify build/bin/altos-term build/bin/altos-jail build/bin/altos-sms build/bin/altos-texts build/bin/altos-mms os/sms/sms os/sms/mms os/sms/mms.conf os/mobile-data/altos-data"
for f in $F; do [ -f $f ] || { echo "missing $f"; exit 1; }; done
L=$(mktemp -d); cp $F $L/; (cd $L && sha256sum * > ../SUMS.$$ && mv ../SUMS.$$ SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS
  for s in altos-spotify sms mms altos-data; do sh -n $s; done
  SMS=$(command -v altos-sms); [ -n "$SMS" ] || { echo "altos-sms not found on the phone"; exit 1; }
  put() { [ -e "$2" ] && cp -p "$2" "$2.good"; install -m 755 "$1" "$2.new"; mv "$2.new" "$2"; } # put SRC DEST, keeps DEST.good
  T=$(date +%Y%m%d-%H%M%S); [ -e /opt/altos-spotify ] && mv /opt/altos-spotify /opt/altos-spotify.old-$T
  mkdir /opt/altos-spotify.new && tar -xpzf altos-spotify.tgz -C /opt/altos-spotify.new && mv /opt/altos-spotify.new /opt/altos-spotify
  put altos-term /usr/bin/altos-term; put altos-jail /usr/sbin/altos-jail; put altos-spotify /usr/bin/altos-spotify
  put altos-sms "$SMS"; put altos-texts /usr/bin/altos-texts; put altos-mms /usr/sbin/altos-mms; put sms /usr/bin/sms; put mms /usr/bin/mms
  put altos-data /usr/sbin/altos-data
  [ -e /etc/altos/mms.conf ] || install -m 600 mms.conf /etc/altos/mms.conf
  sync; ls -ld /opt/altos-spotify; ls -l /usr/bin/altos-term /usr/sbin/altos-jail /usr/bin/altos-spotify "$SMS" /usr/bin/altos-texts /usr/sbin/altos-mms /usr/bin/sms /usr/bin/mms /usr/sbin/altos-data
  echo "Installed. Reboot to start the new versions (/usr/sbin/altos-reboot)."'
