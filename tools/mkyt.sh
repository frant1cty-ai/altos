set -e; Y=$1; tar -xpzf downloads/alpine/alpine-minirootfs-3.24.4-aarch64.tar.gz -C $Y; cp /etc/resolv.conf $Y/etc/; E="/usr/bin/env PATH=/usr/sbin:/usr/bin:/sbin:/bin"
chroot $Y $E apk add --no-cache mpv-libs yt-dlp 2>&1 | tail -1; du -sm $Y | cut -f1 | sed 's/$/ MB: libmpv + yt-dlp/'
chroot $Y $E apk add --no-cache mpv youtube-tui font-dejavu 2>&1 | tail -1; du -sm $Y | cut -f1 | sed 's/$/ MB: plus mpv and youtube-tui/'
chroot $Y $E sh -c 'for p in mpv youtube-tui yt-dlp deno ffmpeg; do printf "%s: " $p; command -v $p || echo none; done; apk info -R youtube-tui 2>/dev/null | tr "\n" " "; mpv --version | head -2; mpv --vo=help; mpv --ao=help | head -12; youtube-tui --version 2>&1 | head -2'
