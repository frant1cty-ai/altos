#!/bin/sh
# install-apn.sh : mobile data on Telus's MMS APN (sp.telus.com), so picture messages can download. Run only with the user's
# yes; it does NOT reboot (the new APN is used from the next boot). Needs build/bin/altos-mdata (tools/mkbins.sh).
# Each replaced file is kept as .good, copied as X.new then moved into place. To go back: echo profile > /etc/altos/data-apn
set -e; cd "$(dirname "$0")/.."
F="build/bin/altos-mdata os/mobile-data/altos-data"
for f in $F; do [ -f $f ] || { echo "missing $f"; exit 1; }; done
L=$(mktemp -d); cp $F $L/; (cd $L && sha256sum * > ../SUMS.$$ && mv ../SUMS.$$ SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS; sh -n altos-data
  put() { [ -e "$2" ] && cp -p "$2" "$2.good"; install -m 755 "$1" "$2.new"; mv "$2.new" "$2"; } # put SRC DEST, keeps DEST.good
  put altos-mdata /usr/sbin/altos-mdata; put altos-data /usr/sbin/altos-data
  sync; ls -l /usr/sbin/altos-mdata /usr/sbin/altos-data
  echo "Installed. Reboot to reconnect mobile data on sp.telus.com (/usr/sbin/altos-reboot)."'
