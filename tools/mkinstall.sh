#!/bin/sh
# mkinstall.sh NEWROOT RESCUEROOT : build full system in empty NEWROOT, refresh RESCUEROOT's init. Deletes nothing.
set -e; N=$1; R=$2; cd "$(dirname "$0")/.."; E="/usr/bin/env PATH=/usr/sbin:/usr/bin:/sbin:/bin"
cp /etc/resolv.conf "$R/etc/resolv.conf"; chroot "$R" $E apk add --no-cache e2fsprogs | tail -1; : > "$R/etc/resolv.conf"
cp os/altos-disk "$R/usr/sbin/altos-disk"; cp os/init-boot "$R/init"; cp os/altos-usb "$R/usr/sbin/altos-usb"; chmod 755 "$R/init"; chroot "$R" $E sh -n /init; chroot "$R" $E sh -n /usr/sbin/altos-usb
chroot "$R" $E sh -c 'for c in switch_root e2fsck mke2fs dropbear mdev; do command -v $c || echo MISSING $c; done; dropbear -h 2>&1 | grep -- "-l"'
tar -xpzf downloads/alpine/alpine-minirootfs-3.24.4-aarch64.tar.gz -C "$N"; cp /etc/resolv.conf "$N/etc/resolv.conf"
chroot "$N" $E apk add --no-cache dropbear busybox-extras iproute2 iw wpa_supplicant e2fsprogs libvterm freetype font-dejavu $(cat os/packages) | tail -1; : > "$N/etc/resolv.conf"
tar -C build/wifi.CWCZ --owner=0 --group=0 --exclude=./rmtfs --exclude=./tmp -cf - vendor system usr etc | tar -xpf - -C "$N" --keep-directory-symlink
tar -C build/wifi.CWCZ --owner=0 --group=0 -cf - rmtfs | tar -xpf - -C "$N"; chmod 700 "$N/rmtfs"
mkdir -p "$N/lib/firmware" "$N/etc/altos" "$N/var/lib/altos" "$N/var/log" "$N/usr/local/bin" "$N/root/.ssh" "$N/config" "$N/newroot" "$N/run" "$N/dev" "$N/proc" "$N/sys"
for f in "$N"/vendor/firmware_mnt/image/* "$N"/vendor/firmware/*; do ln -sf "${f#$N}" "$N/lib/firmware/"; done
install -m 755 os/altos-rc os/wifi-auto "$N/usr/sbin/"; install -m 755 os/wifi-connect.disk "$N/usr/sbin/wifi-connect"; install -m 644 os/altos-usb "$N/usr/sbin/altos-usb"; install -m 755 os/wifi-up "$N/usr/sbin/wifi-up"
install -m 644 os/inittab "$N/etc/inittab"; install -m 755 downloads/claude/claude-2.1.333 "$N/usr/local/bin/claude"; mkdir -p "$N/etc/dropbear"; cp -p "$R/etc/dropbear/dropbear_ed25519_host_key" "$N/etc/dropbear/"; cp -p "$R/root/.ssh/authorized_keys" "$N/root/.ssh/"; chmod 700 "$N/root" "$N/root/.ssh"; sed -i 's|^root:[^:]*:|root:*:|' "$N/etc/shadow"; echo altos > "$N/etc/hostname"
for s in usr/sbin/altos-rc usr/sbin/wifi-auto usr/sbin/wifi-connect usr/sbin/wifi-up usr/bin/altos-ui usr/bin/altos-session; do chroot "$N" $E sh -n /$s && echo "ok $s"; done
chroot "$N" $E sh -c 'for c in altos-term tmux claude rmtfs wpa_supplicant ntpd udhcpc mkswap swapon; do command -v $c >/dev/null || [ -x /usr/local/bin/$c ] || echo MISSING $c; done; ls -l /sbin/init'
sed 's|build/altos.img|build/altos-boot.img|' tools/check.sh | grep mkimg > /dev/null; python3 -I tools/mkimg.py backup/parts/boot_b.img "$R" build/altos-boot.img; chmod 600 build/altos-boot.img
tar -C "$N" --numeric-owner -czf build/altos-system.tgz .; chmod 600 build/altos-system.tgz; du -sh "$N"
