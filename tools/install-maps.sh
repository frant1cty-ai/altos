#!/bin/sh
# install-maps.sh : install Maps (replaces the Spotify tile) over USB. Run only with the user's yes; it does NOT reboot.
# Needs build/bin/altos-term, altos-maptiles (static), altos-gps (tools/mkbins.sh). altos-term only changes after a reboot.
# Sets up the tile jail /opt/altos-maps (uid 5004): root-owned, holding the static tile helper, a copy of the phone's own curl
# with the libraries it loads, the CA bundle and /etc/hosts; altos-term copies resolv.conf in at each start. Only /cache
# (tiles, at most 256 MB) belongs to 5004. altos-gps goes to /usr/sbin (root: the modem's QMI LOC service).
# Each replaced program is kept as .good, copied as X.new then moved into place. Touches no partitions or startup scripts.
set -e; cd "$(dirname "$0")/.."
F="build/bin/altos-term build/bin/altos-maptiles build/bin/altos-gps"
for f in $F; do [ -f $f ] || { echo "missing $f"; exit 1; }; done
file build/bin/altos-maptiles | grep -q 'statically linked' || { echo "altos-maptiles must be static (it runs in a chroot)"; exit 1; }
L=$(mktemp -d); cp $F $L/; (cd $L && sha256sum * > ../SUMS.$$ && mv ../SUMS.$$ SUMS)
tar -C $L -cf - . | sh tools/ssh.sh 'set -e; D=$(mktemp -d); tar -xf - -C $D; cd $D; sha256sum -c SUMS
  [ -x /usr/bin/curl ] && [ -f /etc/ssl/certs/ca-certificates.crt ] || { echo "the phone needs curl and ca-certificates"; exit 1; }
  put() { [ -e "$2" ] && cp -p "$2" "$2.good"; install -m 755 "$1" "$2.new"; mv "$2.new" "$2"; } # put SRC DEST, keeps DEST.good
  R=/opt/altos-maps; for d in $R $R/etc $R/etc/ssl $R/etc/ssl/certs $R/usr $R/usr/bin $R/lib $R/usr/lib $R/dev; do mkdir -p $d; chown root:root $d; chmod 755 $d; done
  mkdir -p $R/cache; chown 5004:5004 $R/cache; chmod 700 $R/cache
  install -m 755 /usr/bin/curl $R/usr/bin/curl.new; mv $R/usr/bin/curl.new $R/usr/bin/curl
  for l in $(/lib/ld-musl-aarch64.so.1 --list /usr/bin/curl 2>&1 | sed -n "s|.*=> \(/[^ ]*\) .*|\1|p; s|^[[:space:]]*\(/lib/ld-musl[^ ]*\) .*|\1|p" | sort -u); do
    install -m 755 "$l" "$R$l.new"; mv "$R$l.new" "$R$l"; done
  install -m 644 /etc/ssl/certs/ca-certificates.crt $R/etc/ssl/certs/ca-certificates.crt
  install -m 644 /etc/hosts $R/etc/hosts; [ -f /etc/resolv.conf ] && install -m 644 /etc/resolv.conf $R/etc/resolv.conf
  [ -c $R/dev/null ] || mknod -m 666 $R/dev/null c 1 3 || echo "note: no /dev/null in the jail (curl output goes to the log)"
  put altos-maptiles $R/altos-maptiles; put altos-gps /usr/sbin/altos-gps; put altos-term /usr/bin/altos-term
  sync; ls -la $R $R/cache; ls -l $R/usr/bin $R/lib $R/usr/lib /usr/sbin/altos-gps /usr/bin/altos-term
  chroot $R /usr/bin/curl --version | head -1 || echo "WARNING: curl does not start in the jail"
  echo "Installed. Reboot to start the new altos-term (/usr/sbin/altos-reboot)."'
