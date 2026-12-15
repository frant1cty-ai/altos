#!/bin/sh
# install-qol.sh : install contacts, text alerts, the sound mode (Ring/Vibrate/Silent), wallpapers and the new lock screen
# over USB. Run only with the user's yes; it does NOT reboot. Needs build/bin/ from tools/mkbins.sh.
# Replaces: altos-term, altos-texts, altos-sms, altos-mms, altos-phoned, /opt/altos-audio/altos-ring; adds altos-wallpaper.
# Each replaced program is kept as .good, copied as X.new then moved into place. The running altos-term, altos-sms and
# altos-phoned keep running the old copies until the reboot. Touches no partitions, startup scripts, PIN or contacts.
set -e; cd "$(dirname "$0")/.."
F="build/bin/altos-term build/bin/altos-texts build/bin/altos-sms build/bin/altos-mms build/bin/altos-phoned build/bin/altos-ring os/altos-wallpaper"
for f in $F; do [ -f $f ] || { echo "missing $f (run tools/mkbins.sh)"; exit 1; }; done
L=$(mktemp -d); cp $F $L/; (cd $L && sha256sum * > ../SUMS.$$ && mv ../SUMS.$$ SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS; sh -n altos-wallpaper
  SMS=$(command -v altos-sms); [ -n "$SMS" ] || { echo "altos-sms not found on the phone"; exit 1; }
  [ -x /opt/altos-audio/altos-ring ] || { echo "/opt/altos-audio/altos-ring not found: is call audio installed?"; exit 1; }
  put() { [ -e "$2" ] && cp -p "$2" "$2.good"; install -m 755 "$1" "$2.new"; mv "$2.new" "$2"; } # put SRC DEST, keeps DEST.good
  put altos-term /usr/bin/altos-term; put altos-texts /usr/bin/altos-texts; put altos-sms "$SMS"; put altos-mms /usr/sbin/altos-mms
  put altos-phoned /usr/sbin/altos-phoned; put altos-ring /opt/altos-audio/altos-ring; put altos-wallpaper /usr/bin/altos-wallpaper
  sync; ls -l /usr/bin/altos-term /usr/bin/altos-texts "$SMS" /usr/sbin/altos-mms /usr/sbin/altos-phoned /opt/altos-audio/altos-ring /usr/bin/altos-wallpaper
  echo "Installed. Reboot to start the new versions (/usr/sbin/altos-reboot), then check touch, a test text and Settings."'
