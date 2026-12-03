#!/bin/sh
set -e; R=$1; cd "$(dirname "$0")/.."; E="/usr/bin/env PATH=/usr/sbin:/usr/bin:/sbin:/bin"
cp os/init-boot "$R/init"; cp os/altos-disk os/altos-usb "$R/usr/sbin/"; chmod 755 "$R/init"; chroot "$R" $E sh -n /init && echo init-ok
T="$R/tmp"; printf 'a altosrescue=1\n' > $T/c1; printf 'a\n' > $T/c0; printf 'X\nPARTNAME=userdata\n' > $T/u1; printf 'PARTNAME=boot_b\n' > $T/u0
truncate -s 16M $T/d1 $T/d0; chroot "$R" $E mke2fs -q -F -t ext4 -L ALTOS -O ^orphan_file,^metadata_csum_seed /tmp/d1; chroot "$R" $E mke2fs -q -F -t ext4 -L data /tmp/d0
t() { chroot "$R" $E sh -c ". /usr/sbin/altos-disk; CMDLINE=/tmp/$1 UEVENT=/tmp/$2 DISK=/tmp/$3; altos_disk_ok && echo MOUNT || echo rescue"; }
echo "good: $(t c0 u1 d1)  rescue-flag: $(t c1 u1 d1)  wrong-part: $(t c0 u0 d1)  wrong-label: $(t c0 u1 d0)"
: > $T/d1; : > $T/d0; python3 -I tools/mkimg.py backup/parts/boot_b.img "$R" build/altos-boot.img; chmod 600 build/altos-boot.img
