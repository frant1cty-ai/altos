#!/bin/sh
# mkspotify.sh : build the Spotify jail root build/altos-spotify.tgz (unpacks to /opt/altos-spotify on the phone).
# Compiles on the PC's own CPU for aarch64 (no qemu for the compile; only apk runs in the aarch64 roots, as usual):
#   unshare -r --map-auto sh tools/mkspotify.sh
# Needs on the PC: rustup (with target aarch64-unknown-linux-musl, added below), clang and lld.
# ncspot is built from source because Alpine's package plays only through PulseAudio; ours plays straight to ALSA, with
# no MPRIS, D-Bus, notifications or clipboard. Profile "optimized" (ncspot's own): no LTO, 16 codegen units.
set -e; V=1.5.1; A=downloads/alpine/alpine-minirootfs-3.24.4-aarch64.tar.gz; E="/usr/bin/env PATH=/usr/sbin:/usr/bin:/sbin:/bin"
TGT=aarch64-unknown-linux-musl; CT=aarch64-alpine-linux-musl
for t in cargo rustup clang ld.lld; do command -v $t >/dev/null || { echo "missing on the PC: $t (rustup: https://rustup.rs; clang and lld from your package manager)"; exit 1; }; done
# use rustup's toolchain even if the system also has its own cargo (which would lack the aarch64 target)
export PATH="$HOME/.cargo/bin:$PATH"
# sha512 of GitHub's v1.5.1 archive, as pinned by Alpine's aports (community/ncspot/APKBUILD)
SUM=e8a56ccb4349c0b14cad280075b9b1f0d105aeeaea537a234535afa1dd21c190f74a1de9edef1ea39bd65133fd17dde911aec452ddc69f3f05b1693bb9905918
T=downloads/ncspot-$V.tar.gz; [ -f $T ] || curl -fL -o $T https://github.com/hrkfdn/ncspot/archive/v$V/ncspot-$V.tar.gz
echo "$SUM  $T" | sha512sum -c -
# 1. sysroot: the phone's libraries and headers (Alpine aarch64); nothing is compiled inside it
S=$(mktemp -d build/spotsys.XXXX); S=$(cd $S && pwd); tar -xpzf $A -C $S; cp /etc/resolv.conf $S/etc/
chroot $S $E apk add --no-cache musl-dev gcc alsa-lib-dev openssl-dev 2>&1 | tail -1
# clang with the Alpine triple finds Alpine's gcc crt files and libgcc in the sysroot
X=$(pwd)/build/xcc-$CT; printf '#!/bin/sh\nexec clang --target=%s --sysroot=%s -fuse-ld=lld "$@"\n' $CT $S > $X; chmod 755 $X
# 2. compile on the host CPU
W=$(mktemp -d build/spotsrc.XXXX); tar -xzf $T -C $W; cd $W/ncspot-$V
# ncspot pins its Rust version (rust-toolchain.toml); add the aarch64 target to that toolchain, which rustup installs here
rustup target add $TGT
env CC_aarch64_unknown_linux_musl=$X AR_aarch64_unknown_linux_musl=$(command -v llvm-ar || command -v ar) CARGO_TARGET_AARCH64_UNKNOWN_LINUX_MUSL_LINKER=$X \
  CARGO_TARGET_AARCH64_UNKNOWN_LINUX_MUSL_RUSTFLAGS="-C target-feature=-crt-static" \
  PKG_CONFIG_ALLOW_CROSS=1 PKG_CONFIG_SYSROOT_DIR=$S PKG_CONFIG_LIBDIR=$S/usr/lib/pkgconfig:$S/usr/share/pkgconfig \
  OPENSSL_DIR=$S/usr OPENSSL_LIB_DIR=$S/usr/lib OPENSSL_INCLUDE_DIR=$S/usr/include \
  cargo build --target $TGT --profile optimized --locked --no-default-features --features alsa_backend,crossterm_backend
cd - >/dev/null; install -m 755 $W/ncspot-$V/target/$TGT/optimized/ncspot build/ncspot.bin; file build/ncspot.bin 2>/dev/null || true
# 3. player root: only what ncspot needs at run time
P=$(mktemp -d build/spotify.XXXX); tar -xpzf $A -C $P; cp /etc/resolv.conf $P/etc/
chroot $P $E apk add --no-cache alsa-lib libssl3 libcrypto3 libgcc ca-certificates 2>&1 | tail -1; : > $P/etc/resolv.conf
install -m 755 build/ncspot.bin $P/usr/bin/ncspot; echo 'music:x:5002:5002::/home/music:/bin/sh' >> $P/etc/passwd; echo 'music:x:5002:' >> $P/etc/group
install -D -m 644 os/spotify/config.toml $P/home/music/.config/ncspot/config.toml; mkdir -p $P/run/altos-music $P/dev/snd
chown -R 5002:5002 $P/home/music $P/run/altos-music; chmod 700 $P/home/music $P/run/altos-music; find $P -xdev -perm /6000 -type f -exec chmod u-s,g-s {} +
echo "setuid left: $(find $P -xdev -perm /6000 -type f | wc -l)"; echo "world-writable outside tmp: $(find $P -xdev -perm -0002 ! -type l ! -path "$P/tmp*" ! -path "$P/var/tmp*" | wc -l)"
# a quick run check (this one step runs under qemu): every library found, and it starts
chroot $P $E sh -c 'printf "missing libraries: "; ldd /usr/bin/ncspot | grep -c "not found" || true; ncspot --version'
du -sm $P | cut -f1 | sed 's/$/ MB/'; tar -C $P --numeric-owner --exclude=./dev/* --exclude=./proc/* -czf build/altos-spotify.tgz .; ls -l build/altos-spotify.tgz; sha256sum build/altos-spotify.tgz
