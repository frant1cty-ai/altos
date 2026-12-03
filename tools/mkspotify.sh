#!/bin/sh
# mkspotify.sh : build the Spotify jail root build/altos-spotify.tgz (unpacks to /opt/altos-spotify on the phone).
# Run on the PC as the other build roots are (aarch64 under qemu): unshare -r --map-auto sh tools/mkspotify.sh
# ncspot is built from source because Alpine's package plays only through PulseAudio; ours plays straight to ALSA, with
# no MPRIS, D-Bus, notifications or clipboard. Uses ncspot's own "optimized" profile (no LTO, 16 codegen units): much
# faster to build under qemu than "release" (full LTO, 1 unit), slightly bigger binary.
set -e; V=1.5.1; A=downloads/alpine/alpine-minirootfs-3.24.4-aarch64.tar.gz; E="/usr/bin/env PATH=/usr/sbin:/usr/bin:/sbin:/bin"
# sha512 of GitHub's v1.5.1 archive, as pinned by Alpine's aports (community/ncspot/APKBUILD)
SUM=e8a56ccb4349c0b14cad280075b9b1f0d105aeeaea537a234535afa1dd21c190f74a1de9edef1ea39bd65133fd17dde911aec452ddc69f3f05b1693bb9905918
T=downloads/ncspot-$V.tar.gz; [ -f $T ] || curl -fL -o $T https://github.com/hrkfdn/ncspot/archive/v$V/ncspot-$V.tar.gz
echo "$SUM  $T" | sha512sum -c -
# 1. build root
B=$(mktemp -d build/spotbuild.XXXX); tar -xpzf $A -C $B; cp /etc/resolv.conf $B/etc/
chroot $B $E apk add --no-cache cargo alsa-lib-dev openssl-dev pkgconf 2>&1 | tail -1
tar -xzf $T -C $B/root; chroot $B $E sh -c "cd /root/ncspot-$V && cargo build --profile optimized --locked --no-default-features --features alsa_backend,crossterm_backend" 2>&1 | tail -3
install -m 755 $B/root/ncspot-$V/target/optimized/ncspot build/ncspot.bin
# 2. player root: only what ncspot needs at run time
P=$(mktemp -d build/spotify.XXXX); tar -xpzf $A -C $P; cp /etc/resolv.conf $P/etc/
chroot $P $E apk add --no-cache alsa-lib libssl3 libgcc ca-certificates 2>&1 | tail -1; : > $P/etc/resolv.conf
install -m 755 build/ncspot.bin $P/usr/bin/ncspot; echo 'music:x:5002:5002::/home/music:/bin/sh' >> $P/etc/passwd; echo 'music:x:5002:' >> $P/etc/group
install -D -m 644 os/spotify/config.toml $P/home/music/.config/ncspot/config.toml; mkdir -p $P/run/altos-music $P/dev/snd
chown -R 5002:5002 $P/home/music $P/run/altos-music; chmod 700 $P/home/music $P/run/altos-music; find $P -xdev -perm /6000 -type f -exec chmod u-s,g-s {} +
echo "setuid left: $(find $P -xdev -perm /6000 -type f | wc -l)"; echo "world-writable outside tmp: $(find $P -xdev -perm -0002 ! -type l ! -path "$P/tmp*" ! -path "$P/var/tmp*" | wc -l)"
chroot $P $E sh -c 'printf "missing libraries: "; ldd /usr/bin/ncspot | grep -c "not found" || true; ncspot --version'
du -sm $P | cut -f1 | sed 's/$/ MB/'; tar -C $P --numeric-owner --exclude=./dev/* --exclude=./proc/* -czf build/altos-spotify.tgz .; ls -l build/altos-spotify.tgz; sha256sum build/altos-spotify.tgz
