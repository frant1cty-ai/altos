#!/bin/sh
R=$1; E="/usr/bin/env PATH=/usr/sbin:/usr/bin:/sbin:/bin"
for c in mdev dropbear ip busybox-extras iw reboot; do chroot "$R" $E /bin/sh -c "command -v $c" || echo "MISSING $c"; done
chroot "$R" $E busybox-extras --list | grep -x udhcpd || echo MISSING udhcpd
ls -ln "$R/root/.ssh/authorized_keys" "$R/etc/dropbear" "$R/init"; grep ^root "$R/etc/passwd" "$R/etc/shadow"
python3 -I tools/mkimg.py backup/parts/boot_b.img "$R" build/altos.img && chmod 600 build/altos.img
