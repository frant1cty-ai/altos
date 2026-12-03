#!/bin/sh
# install-photo.sh : install the picture message viewer over USB. Run only with the user's yes; it does NOT reboot.
# Needs build/bin/altos-term, altos-texts, altos-photo (tools/mkbins.sh). altos-term only changes after a reboot.
# Each replaced program is kept as .good, copied as X.new then moved into place. Touches no partitions or startup scripts.
set -e; cd "$(dirname "$0")/.."
F="build/bin/altos-term build/bin/altos-texts build/bin/altos-photo"
for f in $F; do [ -f $f ] || { echo "missing $f"; exit 1; }; done
file build/bin/altos-photo | grep -q 'statically linked' || { echo "altos-photo must be static (it runs in an empty chroot)"; exit 1; }
L=$(mktemp -d); cp $F $L/; (cd $L && sha256sum * > ../SUMS.$$ && mv ../SUMS.$$ SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS
  put() { [ -e "$2" ] && cp -p "$2" "$2.good"; install -m 755 "$1" "$2.new"; mv "$2.new" "$2"; } # put SRC DEST, keeps DEST.good
  # the decoder jail: a root-owned folder holding nothing but the static decoder (uid 5003 can read and run it, not change it)
  mkdir -p /opt/altos-photo; chown root:root /opt/altos-photo; chmod 755 /opt/altos-photo
  put altos-photo /opt/altos-photo/altos-photo; put altos-texts /usr/bin/altos-texts; put altos-term /usr/bin/altos-term
  sync; ls -ld /opt/altos-photo; ls -l /opt/altos-photo/altos-photo /usr/bin/altos-texts /usr/bin/altos-term
  echo "Installed. Reboot to start the new altos-term (/usr/sbin/altos-reboot)."'
