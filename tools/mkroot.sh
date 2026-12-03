#!/bin/sh
# mkroot.sh NEWDIR : run inside "unshare -r --map-auto"; NEWDIR must be empty. Removes nothing.
set -e; R=$1; cd "$(dirname "$0")/.."
tar -xpzf downloads/alpine/alpine-minirootfs-3.24.4-aarch64.tar.gz -C "$R"
cp /etc/resolv.conf "$R/etc/resolv.conf"
chroot "$R" /sbin/apk add --no-cache dropbear busybox-extras iproute2 iw wpa_supplicant
: > "$R/etc/resolv.conf"
mkdir -p "$R/root/.ssh" "$R/etc/dropbear"; cp keys/id_ed25519.pub "$R/root/.ssh/authorized_keys"
chmod 700 "$R/root" "$R/root/.ssh"; chmod 600 "$R/root/.ssh/authorized_keys"
sed -i 's|^root:[^:]*:|root:*:|' "$R/etc/shadow"
chroot "$R" /usr/bin/dropbearkey -t ed25519 -f /etc/dropbear/dropbear_ed25519_host_key | grep -i fingerprint
cp os/init "$R/init"; chmod 755 "$R/init"; chroot "$R" /bin/sh -n /init && echo init-syntax-ok
for c in mdev dropbear ip busybox-extras iw; do chroot "$R" /usr/bin/env PATH=/usr/sbin:/usr/bin:/sbin:/bin /bin/sh -c "command -v $c"; done
python3 -I tools/mkimg.py backup/parts/boot_b.img "$R" build/altos.img; chmod 600 build/altos.img
