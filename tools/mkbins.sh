#!/bin/sh
# mkbins.sh : cross-compile altos-term, altos-jail and the texts/MMS programs for the phone on the PC's own CPU (no qemu for the compile).
#   unshare -r --map-auto sh tools/mkbins.sh      -> build/bin/: altos-term altos-splash altos-jail altos-sms altos-texts altos-mms altos-photo altos-mdata
#                                                   altos-phoned altos-ring altos-maptiles altos-gps (calls; altos-ring runs with the ALSA in /opt/altos-audio/root)
# Needs clang and lld. The sysroot is an Alpine aarch64 root with the headers and libraries (only apk runs in it).
set -e; cd "$(dirname "$0")/.."; A=downloads/alpine/alpine-minirootfs-3.24.4-aarch64.tar.gz; E="/usr/bin/env PATH=/usr/sbin:/usr/bin:/sbin:/bin"; CT=aarch64-alpine-linux-musl
for t in clang ld.lld; do command -v $t >/dev/null || { echo "missing on the PC: $t"; exit 1; }; done
S=$(ls -d build/termsys.* 2>/dev/null | head -n 1); if [ -z "$S" ]; then S=$(mktemp -d build/termsys.XXXX); tar -xpzf $A -C $S; cp /etc/resolv.conf $S/etc/
  chroot $S $E apk add --no-cache musl-dev gcc linux-headers libvterm-dev freetype-dev 2>&1 | tail -1; : > $S/etc/resolv.conf; fi
[ -e $S/usr/include/alsa/asoundlib.h ] || { cp /etc/resolv.conf $S/etc/; chroot $S $E apk add --no-cache alsa-lib-dev 2>&1 | tail -1; : > $S/etc/resolv.conf; }
S=$(cd $S && pwd); CC="clang --target=$CT --sysroot=$S -fuse-ld=lld"; mkdir -p build/bin
$CC -O2 -Wall -Wextra -Wno-misleading-indentation -I$S/usr/include/freetype2 -o build/bin/altos-term os/altos-term.c -lvterm -lfreetype -lutil -lm
$CC -O2 -Wall -Wextra -o build/bin/altos-jail os/altos-jail.c
$CC -O2 -Wall -Wextra -Wno-misleading-indentation -I$S/usr/include/freetype2 -o build/bin/altos-splash os/altos-splash.c -lfreetype -lm # boot animation, run by altos-ui
for p in altos-sms altos-mms; do $CC -O2 -Wall -Wno-unused-function -Ios/sms -o build/bin/$p os/sms/$p.c; done # libc only
$CC -O2 -Wall -Wno-unused-function -Wno-misleading-indentation -Ios/sms -I$S/usr/include/freetype2 -o build/bin/altos-texts os/sms/altos-texts.c -lfreetype -lm # draws its own pixels (os/sms/texts-px.h)
$CC -O2 -static -Wall -o build/bin/altos-photo os/photo/altos-photo.c # static: it runs in an empty chroot (/opt/altos-photo)
$CC -O2 -static -Wall -Wno-unused-function -o build/bin/altos-maptiles os/maps/altos-maptiles.c -lm # Maps tiles: static, runs jailed in /opt/altos-maps (uid 5004)
$CC -O2 -Wall -Wno-misleading-indentation -o build/bin/altos-gps os/maps/altos-gps.c -lm # /usr/sbin/altos-gps: the modem's GPS (QMI LOC), only while Maps is open
$CC -O2 -Wall -o build/bin/altos-mdata os/mobile-data/mdata.c # libc only; /usr/sbin/altos-mdata
# altos-phoned is built with gcc in the aarch64 build root (qemu), as before: the clang build segfaulted on every start on the
# phone (2026-12-14, cause not found), while the gcc build runs. libc only; /usr/sbin/altos-phoned
G=$(ls -d build/cc.* 2>/dev/null | head -n 1); [ -n "$G" ] && [ -x $G/usr/bin/gcc ] || { echo "missing build/cc.* (gcc build root) for altos-phoned"; exit 1; }
mkdir -p $G/ph; cp os/calls/altos-phoned.c $G/ph/; chroot $G $E sh -c 'cd /ph && gcc -O2 -Wall -Wno-misleading-indentation -o altos-phoned altos-phoned.c'
cp $G/ph/altos-phoned build/bin/altos-phoned
$CC -O2 -Wall -o build/bin/altos-ring os/calls/altos-ring.c -lasound -lm # /opt/altos-audio/altos-ring, started by altos-ring-run
file build/bin/* 2>/dev/null || true
for b in altos-term altos-splash altos-jail altos-sms altos-texts altos-mms altos-mdata; do cp build/bin/$b $S/tmp/; chroot $S $E sh -c "ldd /tmp/$b | grep -c 'not found' | sed 's/^/$b missing libraries: /'" || true; done
sha256sum build/bin/*
