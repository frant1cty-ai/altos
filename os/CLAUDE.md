# AltOS on a Cat S62

You are running as root on the phone itself. AltOS is the stock Cat S62 kernel (4.19.157, Qualcomm SDM660)
with an Alpine 3.24 (musl, busybox init) userland. There is no Android running.

## Never do these
- Never write to `/dev/mmcblk0` or any partition other than the mounted root (`/dev/mmcblk0p69`). No `dd`, `mkfs`,
  partition editing, or bootloader flashing. `modemst1/2` (p52, p53), `persist` (p54), `fsg` (p11), `fsc` (p48),
  `devinfo` (p36), `sec` (p45) and all `xbl/abl/tz/rpm/hyp/pmic/keymaster` partitions hold irreplaceable or
  boot-critical data. Damage there can permanently brick the phone or lose its IMEI and SIM unlock.
- Never boot or restore stock Android while AltOS is installed. On 2026-12-01 the bootloader fell back to Android in slot A,
  which mounted our root, added folders and asked to wipe it. If a recovery screen appears, choose nothing and tell the user.
- The slot B "successful" mark lives in the partition table and must not be touched from here. Flashing boot_b or changing
  slots can clear it; after about 7 starts without it the phone falls back to Android. Only the PC session checks and sets it.
- Never upload, print or commit `/rmtfs`, `/vendor/firmware_mnt`, `/etc/altos/wpa.conf`, `/etc/dropbear`,
  `/root/.claude/.credentials.json`, `/root/.ssh` or `/opt/altos-spotify/home/music/.cache` (Spotify sign-in). `/rmtfs` contains this phone's modem identity.
- Do not change `/rmtfs`, the `rmtfs` options, or anything that would make the modem use the real partitions.
- Ask the user before: rebooting, opening network ports, removing packages, or changing the startup scripts below.

## How it starts
1. Bootloader loads `boot_b` (stock kernel + our initramfs). Its `/init` is `os/init-boot`: it mounts p69 only if the
   partition name is `userdata` and the label is `ALTOS`, otherwise it stays in a rescue system with SSH over USB.
2. `/sbin/init` (busybox, `/etc/inittab`) runs `/usr/sbin/altos-rc`: USB network + SSH (`altos-usb`), zram, then Wi-Fi.
3. Shutdown: init runs `altos-down`, which stops every program, then makes / read-only. init runs its shutdown action
   BEFORE killing processes, so `altos-down` must do it. The CPU governor is set to `schedutil` in `altos-rc`.
4. `altos-ui` first plays the boot animation (`altos-splash`, once per boot: marker `/run/altos-splash`, off switch
   `/etc/altos/no-splash`, log `/var/log/altos-splash.log`, at most 25 s), then runs `altos-term` (screen, home screen, settings, keyboards), which runs tmux session `main` with `altos-session`
   (Claude) in window 0. Home tiles open tmux windows: Texts (`texts`; the dialer's Contacts button opens it on its Contacts screen), YouTube (`youtube`), Terminal (`shell`). The Maps tile (it replaced Spotify; Spotify's code stays, with no tile) opens no window: altos-term draws the map itself (see the table). Settings > Wi-Fi opens `wifi` (wifi-connect). The Cheat sheet tile (its icon is the white
   AltOS logo) opens no window: altos-term shows `/usr/share/altos/cheatsheet.md` (the repository's CHEATSHEET.md) read-only, drag to scroll.

| File on the phone | Source | Purpose |
|---|---|---|
| `/usr/bin/altos-term` | `os/altos-term.c` | Framebuffer terminal (libvterm, FreeType), home screen, settings page, phone-style and terminal keyboards, status bar, sleep timer, PIN lock, and the only drawer of video frames |
| `/usr/bin/altos-video`, `/usr/sbin/altos-jail`, `/opt/altos-video` | `os/altos-video`, `os/altos-jail.c`, `os/altos-play.c` | YouTube: youtube-tui and libmpv run jailed as uid 5001 in `/opt/altos-video`; frames go to altos-term over a socket and sealed shared memory (`os/altos-video.h`); the full-screen mark (top left of the picture) asks for V_MODE 1: the player turns the picture clockwise (`vf transpose`) and renders 1080 x 1920, which altos-term draws over the whole screen until the corner mark, Home, the lock, a call or the end. libmpv's software renderer uses swscale fast-bilinear (`sws-allow-zimg=no`): about half the CPU of zimg. Sound is always 16-bit stereo 48 kHz with a 160 ms ALSA buffer in 8 periods (`alsa-buffer-time=160000`, 20 ms periods) plus mpv's own 1 s buffer: the msm PCM driver refuses most buffer requests (which ones depends on rate and channels: 100 ms worked for a mono clip but not for YouTube's stereo) and then falls back to 5.6 s in 348 ms periods, and its position only moves once a period, which put mpv 0.6 s out of sync and made it drop nearly every frame (choppy, skipping). Check `[ao/alsa] buffersize` in a test log; `os/tests` playhost `PLAYMODE=1` with a test build whose TEST_FILE is a YouTube link measures a real stream. After an underrun, or the reset a seek does, the driver stalls every write (`msm_pcm_playback_copy: wait_event_timeout`) until the device is reopened, so altos-play sends `ao-reload` on every seek and on an underrun. Test playhost with the real sound device (volume stays 0, nothing is heard); `SEEKMODE=1` does twelve jumps. Build altos-play with gcc in `build/yt.*` (`gcc -O2 -o altos-play os/altos-play.c -lmpv`); `os/tests/playhost.c` drives it. Plays through the speaker; the jail holds only the playback and control devices and its syscall filter refuses every mixer write |
| `/opt/altos-photo/altos-photo` | `os/photo/altos-photo.c` (stb_image) | Photo viewer: tapping "tap to view" under a picture message in Texts runs this static decoder jailed as uid 5003 in the otherwise empty `/opt/altos-photo` (`altos-jail 5003 /opt/altos-photo /altos-photo 1080 2026`). Texts writes the result to `/run/altos-photo.new` (root, 0600) and renames it to `/run/altos-photo`; altos-term (inotify) checks owner, mode and size, reads it once, deletes it and shows it full screen until a tap, Home, the lock, screen off, a call or video. Never shown while locked |
| `/opt/altos-maps`, `/usr/sbin/altos-gps`, `/var/lib/altos/maps.conf` | `os/altos-maps.h`, `os/maps/` | Maps (home tile): altos-term draws OpenStreetMap tiles (dark tint, the "© OpenStreetMap contributors" line must stay). Tiles come from `altos-maptiles`, a static helper jailed as uid 5004 in `/opt/altos-maps` (its own copy of curl, CA bundle, hosts; resolv.conf copied in by altos-term), which fetches with a distinct User-Agent, caches in `/opt/altos-maps/cache` (5004 only, 256 MB, refetched after 30 days), decodes PNG and hands raw 256x256 pixels over a pipe (`MT01` header). OSM's tile policy forbids bulk or offline downloads: don't add them with OSM tiles. `altos-gps` (root) reads the modem's GPS over QMI LOC (QRTR service 16): F/S/W/X lines; it never changes the engine lock. Both helpers run only while Maps is shown, unlocked, screen on and no call. maps.conf (root 0600) keeps the view and the GPS switch. Log `/var/log/altos-maps.log` |
| `/usr/bin/altos-spotify`, `/opt/altos-spotify` | `os/spotify/`, `tools/mkspotify.sh` | Spotify: ncspot (built with ALSA output only) runs jailed as uid 5002 in `/opt/altos-spotify`, in tmux window `spotify`, keyboard only. altos-term uses its socket (`/opt/altos-spotify/run/altos-music/ncspot/ncspot.sock`, owner checked) only to pause it for calls and YouTube, resume after a call, and set its volume |
| `/var/lib/altos/contacts` | `os/contacts.h` (shared parser) | Contacts: one `NUMBER<TAB>NAME` per line, root 0600. Written only by `altos-texts` (Contacts screen, or `altos-texts contacts [add NUMBER NAME \| del NUMBER]` from a shell). Read by altos-term (names on the call screen, recent calls, dialer, text alerts, lock screen) and Texts. Names are cleaned on every read (no control, bidi or invisible characters, 40 characters). Matching uses the last 10 digits |
| `/run/altos-unread` | `os/sms/altos-texts.c` (`--unread`) | Text alerts: `U UNREAD NEWEST KEY NEW`, root 0600, never any message text. `altos-sms` and `altos-mms` run `altos-texts --unread new` after saving a message; Texts rewrites it while open; altos-term (inotify on /run) turns NEW 1 with a newer message into a bar line (unlocked only), a Texts tile badge, the count and sender name on the lock screen, and by the sound mode a chime, a buzz or nothing |
| `/usr/bin/altos-wallpaper`, `/var/lib/altos/wallpaper` | `os/altos-wallpaper` | `altos-wallpaper PICTURE` decodes a picture in the photo jail into the "Photo" wallpaper (AP01, root 0600); altos-term scales it to fill the screen and darkens it. `altos-wallpaper off` moves it aside |
| `/usr/sbin/altos-audio-up`, `/opt/altos-audio/step` | `os/altos-audio-up`, `os/altos-audio-step` | Speaker at startup: 28 vendor audio modules, audio processor (ADSP), routing |
| `/usr/bin/altos-splash` | `os/altos-splash.c`, `os/altos-logo.h` | Boot animation (about 9 s): green retro terminal with this boot's first kernel lines, a CRT glitch, a white flash, then the logo on purple with rays, rings, sparks, the "AltOS" wordmark, a loading bar and "Developed by Thomas Booth-MacLean". Draws on fb0 (double-buffered with the pan, ends on the first buffer), sets the backlight to ui.conf's brightness, reads no input. Fonts: DejaVu in `/usr/share/fonts/dejavu`. The design is `os/logo/boot-animation-preview.html`. `altos-splash --bench` times every frame in memory without touching the screen (about 13-19 ms a frame on the phone, 4 threads) |
| `/usr/share/altos/sounds/ringtone.wav`, `notification.wav` | `os/sounds/` (`tools/mksounds.sh`) | The user's own ringtone (looped while a call rings, 5 ms fade at the loop point) and text sound (played once, at most 5 s), made from the user's "AltOS Ringtone" and "AltOS Notification" files. `altos-ring` plays them; they must be 16-bit PCM WAV at 48 kHz (it has no decoder or resampler). A missing or bad file falls back to the built-in two-note chime (the reason goes to stderr). Replacing a file changes the sound with no rebuild or reboot |
| `/usr/share/altos/cheatsheet.md` | `CHEATSHEET.md` | The command cheat sheet behind the home screen's Cheat sheet tile. altos-term reads it each time the tile is tapped (at most 128 KB, a regular file, no symlink) and draws it in the monospace font: headings purple, commands on a dark band, tables as the command with its meaning indented under it. Read-only; editing the file changes the page with no rebuild |
| `/usr/share/altos/fonts/` | `os/fonts/` (`tools/mkfonts.sh`) | AltOS 2.0: Inter (Display ExtraLight, Light, Regular, Medium, SemiBold; SIL Open Font License, `OFL.txt`), cut down to Latin. altos-term uses it for the home and lock screens; without it they fall back to DejaVu |
| `os/altos-gfx.h`, `os/altos-icons.h` | `os/icons/*.svg`, `tools/mkicons.py` | AltOS 2.0 drawing, built into altos-term: anti-aliased rounded shapes, frosted glass (a blurred copy of the wallpaper, `wblur`), soft tile shadows (baked into `whome`), Inter text (`itext`), and white line icons rasterized at build time (regenerate with `python3 tools/mkicons.py`, needs cairosvg) |
| `os/altos-logo.h` | `os/logo/altos-logo.png`, `tools/mklogo.py` | The AltOS logo (the user's hand-drawn exclamation mark, purple), generated; altos-term draws it in the status bar on home and the lock screen, by the Settings title (with the credit line under Power off) and on the power-off screen |
| `/usr/bin/altos-session`, `altos-ui` | `os/` | Gets online, runs `claude`, restarts it |
| `/usr/sbin/altos-rc`, `altos-usb` | `os/` | System start, USB network and SSH (USB only, key only) |
| `/usr/sbin/wifi-up`, `wifi-auto`, `wifi-connect` | `os/` (`wifi-connect.disk`) | Modem/Wi-Fi bring-up, rejoin, join a network |
| `/usr/sbin/altos-reboot`, `altos-down` | `os/altos-reboot.c`, `os/altos-down` | Clean restart (`altos-reboot`, `altos-reboot bootloader`) and clean shutdown |

The source here is a copy. The master copy and the boot image tools are on the user's PC; the boot image cannot be
rebuilt on the phone yet. Tell the user which files you changed so they can be copied back.

## Facts that took effort to learn
- `/dev/fb0`: 1080x2160, 32 bpp, stride 4352, RGBA byte order. The driver allocates memory only on `mmap`, and
  needs `FBIOPAN_DISPLAY` after drawing. It has two pages (`yres_virtual` 4320): altos-splash and altos-term draw off screen
  and pan to the finished page, so nothing half-drawn is shown. Screenshot: `dd if=/dev/fb0 bs=4352 count=2160 skip=$(cut -d, -f2 /sys/class/graphics/fb0/pan)` (the page shown: altos-term alternates two).
- Touch is `fts_ts` (multitouch type B); the power key is on `qpnp_pon`. Find input devices by name, not number.
- Backlight: `/sys/class/leds/lcd-backlight/brightness` (0-255).
- Wi-Fi needs, within 300 s of boot: `qrtr-ns`, `rmtfs` (file copies in `/rmtfs`), `pd-mapper`, `tftp_server` and
  `cnss-daemon` (stock Android binaries with a stub `libperipheral_client`), then the modem, then `qca_cld3_wlan.ko`.
- The kernel loads only modules signed with the vendor's key, so you cannot build kernel modules. There is no `VT`,
  no `devtmpfs` (nodes come from `mdev`, rules in `/etc/mdev.conf`) and no user or PID namespaces.
- `pd-mapper` drops privileges and needs `/dev/urandom` world-readable.
- The clock starts near 1970 until `ntpd` runs, so TLS fails until then.
- Android's thermal manager is absent. Check `/sys/class/thermal/*/temp` before long heavy jobs, and stop at 60 C.

## Screen lock and settings (all inside altos-term)
- Never read, print, change or delete `/etc/altos/pin` (salted SHA-512 hash) or `/var/lib/altos/pin-fails`, and never weaken
  the lock. A missing PIN file means no lock; a damaged one must stay locked. The user can reset it over USB SSH.
- While `ui != 0` nothing from the terminal may be drawn and no touch may reach it. Keep the tests for this passing, and
  when you change lock code, break it on purpose to prove a test fails.
- Power off (home screen and Settings) needs two taps 0.4 to 4 s apart, then sends SIGUSR2 to busybox init, which unmounts and powers off.
  Do not make it one tap, and do not call `reboot(2)` directly from the terminal program. Home and Settings must stay
  unreachable while locked.
- Plugged in is detected from the battery status: `usb/online` stays 0 on a PC port.
- `/var/lib/altos/ui.conf` holds `brightness sleep keyboard extra-row volume wallpaper sound` (keyboard 0 phone, 1 terminal; volume 0-15;
  wallpaper 0 Plain, 1 Dusk (default), 2 Aurora, 3 Night, 4 Photo; sound 0 Ring, 1 Vibrate, 2 Silent). altos-phoned reads volume and sound:
  Vibrate rings at level 0 (buzz only), Silent starts no ringer (the call screen still shows).
- Times are 12-hour everywhere ("9:01 PM": `hm12()` in altos-term, `when()` in Texts, the `sms` list).
- Lock screen (ui 1): wallpaper, clock, date, then "N new texts · NAME" and "N missed calls" (who, never what), then the PIN pad.
  AltOS 2.0 look (home and lock only): frosted-glass tiles with coloured icon badges, round glass PIN keys centred in the unchanged
  300 x 210 touch boxes, a see-through status bar, a thin Inter clock. A digit tap redraws only the PIN line (`pinband()`). Dusk is
  the redesign's violet glow with two waves. Tile and key positions, touch areas and every lock rule are unchanged.
  The wallpaper is drawn only behind home and the lock screen (`bgon()`), never behind the terminal, settings, a PIN change or a call.
- Text alerts: Ring = the text sound (`/usr/share/altos/sounds/notification.wav`, else the built-in chime) + buzz (`altos-ring-run LEVEL once`), Vibrate = buzz, Silent = nothing; Ring and Vibrate turn the screen on
  for about 12 s (locked if a PIN is set). No sound or wake during a call. Tapping the bar line opens Texts; it is never shown while locked.
- The accent colour is purple (#9370DB, the ACR/ACG/ACB macros in altos-term.c); warnings are red.
- Signal meters (right of the bar, every page): cell bars from altos-phoned's `S BARS RAT` line (bars 0-4; RAT LTE/5G/3G/2G/EV/1x;
  `S 0 -` no service, shown as "no svc"; `S -1 -` unknown: dark bars, no label), and a Wi-Fi fan from wlan0's level in
  `/proc/net/wireless` (dark when not joined; all arcs purple when joined but no level, e.g. as a hotspot). Thresholds:
  LTE RSRP -85/-95/-105/-115, 3G/2G RSSI -89/-97/-103/-107, Wi-Fi -55/-66/-77/-88 dBm. Temperatures come from the `cpu*-usr` thermal zones.
- Copy and paste (altos-term, terminal page only, so it works in Claude, Terminal, Texts and Contacts): a 0.5 s still press on the
  text selects the word under the finger (a blank: nothing, the bar then offers only Paste); keep holding and drag to move the end;
  the purple marks at either end can be dragged afterwards. A floating bar offers Copy, Paste and Select all; a tap elsewhere drops the
  selection. The clipboard is `/run/altos-clip` (root 0600, gone at power off; never commit or print it). Paste reads it only if it is
  a regular file of root's that nobody else can write, at most 16 KB, no symlink, and types it into the program: control,
  invisible and direction characters are dropped; a program that asked for bracketed paste (Claude) gets the lines between the paste
  marks, anything else (shell, Texts, Contacts) gets one line with newlines and tabs as spaces, so a paste never runs a command or
  sends a text. Selection and bar are never drawn locked, on another page, in a call or with the screen off; the lock, screen off,
  a page change and hiding the keyboard drop them. From a root shell, `printf %s TEXT > /run/altos-clip` puts TEXT on the clipboard.
- Test build flags: see `tools/uitest.sh`. Do not name a test variable `fails`: the program has one, and C merges them.

- The home screen and settings are drawn only when `ui == 0` and act only on release of a touch that began after the last
  lock or page change (`pgen`). Video frames are drawn only on the app page (`vmay()`); leaving it pauses the player.
- The clock uses `/etc/localtime` (copied from the user's PC, America/Vancouver). Alpine has no tzdata installed.
- Sound: `altos-audio-up` runs once after the Wi-Fi helpers. It pauses `pd-mapper` while loading `q6_pdr` and `q6_notifier`
  (otherwise the audio drivers miss the ADSP's "up" and no sound card appears), starts the ADSP, loads the rest and routes
  `MultiMedia1` to `SEC_MI2S_RX` (the AW881xx speaker amplifier). `/var/lib/altos/audio-start` says `trying` if a start never
  finished; then sound stays off at every boot until the user decides. `touch /etc/altos/no-audio` turns it off.
  Never raise `aw881xx_rx_volume` or play loud test sounds; volume is the player's (0-100, from the volume buttons, 16 steps).
  Mixer tools: `/opt/altos-audio/root` (needs `ALSA_CONFIG_DIR` and `ALSA_CONFIG_PATH`, see `step`). No microphone path is opened.
- Calls: `altos-phoned` (`os/calls/altos-phoned.c`) is the only program using the modem's voice service (QMI VOICE, QRTR
  service 9). altos-term and `phone list|dial N|answer|end|mute on|off` talk to it over /run/altos-phone.sock (root only).
  It refuses emergency/service numbers and anything that is not 10-15 digits: AltOS cannot make emergency calls yet.
  Call audio (`/opt/altos-audio/altos-callaudio`: earpiece + microphone 1) runs only while a call is connected.
  Speaker button on the call screen (beside Mute, lit while on; `phone`-side: `altos-phoned cli speaker on|off`): altos-phoned
  restarts altos-callaudio with `speaker`, which routes `SEC_MI2S_RX_Voice Mixer VoiceMMode1` to the loudspeaker (AW881xx,
  volume untouched) and sets microphone 1 to level 3 instead of 6, because no echo cancelling (ACDB) is loaded. Mute is kept
  across the switch; a failed speaker route falls back to the earpiece; every call starts on the earpiece. On speaker the
  screen does not turn off 10 s into the call. The status bar shows `speaker`.
  Calls go over 3G (Telus CSFB); VoLTE does not work. Log: /var/lib/altos/calls. Off switch: /etc/altos/phone-off.
  While a call is up, altos-term shows only the call screen (even over the lock screen) and only its buttons work.
  Ringing: altos-phoned starts `/opt/altos-audio/altos-ring-run LEVEL` (the ringtone `/usr/share/altos/sounds/ringtone.wav`, looped, else the built-in chime, on stream hw:0,1 + a buzz every 4 s) while a call rings
  in; volume buttons send SILENCE. 10 s into a connected call altos-term turns the screen off without locking.
  Never place test calls to numbers the user has not given you in this session, and never to emergency numbers.
  altos-phoned also asks the modem's network service (QMI NAS, QRTR service 3, GET_SIG_INFO 0x4F) for the signal every 15 s on a
  second socket that never blocks the voice code; three unanswered asks make it look the port up again and report unknown.
- Picture/group messages (MMS): `altos-mms` (`os/sms/altos-mms.c`, codec `os/sms/mms.h`) downloads what a WAP push announces,
  only over mobile data and never while roaming, into `/var/lib/altos/sms/mms/`; `sms` lists them with file paths, Texts opens
  photos full screen (see altos-photo above); `mms send N[,N...] [-m TEXT] PHOTO...` sends. Mobile data connects on APN `sp.telus.com` (Telus MMS only works there; override `/etc/altos/data-apn`,
  `profile` uses the modem profile's APN). Settings `/etc/altos/mms.conf`, off switch `/etc/altos/mms-off`,
  log `/var/log/altos-mms.log`, state per message in `/var/lib/altos/sms/mms/index`. Retry: `mms fetch`.
- Spotify needs Premium. Sign-in is OAuth: ncspot prints a link and waits on 127.0.0.1; the user signs in on the PC and
  `tools/spotify-login.sh` (PC) hands the code over. Only one player can hold the speaker: Spotify and YouTube pause each other.
- `texts-on`/`texts-off` (from the SMS work) install OLD terminal builds without video or the home screen. Do not run them.

## Changing things safely
- Replace running scripts by writing `file.new` and then `mv file.new file`, never in place.
- Before replacing a working file, save it as `file.good`. Check shell scripts with `sh -n`.
- `altos-term` grabs the touchscreen (`EVIOCGRAB`). It must open input devices with `O_CLOEXEC`: an early version
  leaked the grab to the tmux server, so restarting it killed touch until a reboot. That version is
  `/usr/bin/altos-term.old-leaks-touch`: never start it. `altos-term.good` is the current working program.
- Never restart `altos-term` in place to try a build. Run its tests (`os/tests/altos-term-test.c`, which includes
  `altos-term.c`, so copy it beside that file first) and
  have the user install, reboot and confirm touch. If touch dies, only a reboot frees the grab; SSH still works.
- Do NOT `apk add` compilers or -dev packages into the live system: that can upgrade zlib, which dropbear (SSH) links.
  Build in an isolated apk root (`apk --root DIR --initdb`, same repositories and keys) with gcc musl-dev
  linux-headers libvterm-dev freetype-dev pkgconf, plus libpng-dev for the tests. Build with:
  `gcc -O2 -o altos-term altos-term.c $(pkg-config --cflags --libs vterm freetype2) -lutil`
- Do not upgrade or remove musl, busybox, zlib, dropbear or tmux without asking: they keep the phone reachable.
- RAM is about 3.6 GB with 1.5 GB of compressed swap. Keep parallel builds to `-j2`.

## Leftovers
`/apex /app-staging /bootchart /local /misc /preloads /unencrypted` were made by Android on 2026-12-01. Harmless; ask the
user before removing them. `resgid=1065` in the mount options is also left from Android.

## Known gaps
No disk encryption (the PIN only stops casual access: fastboot and the USB SSH key bypass it), no WPA3, cameras untested, VoLTE or emergency calls, speakerphone without echo cancelling, no audio calibration (ACDB) loaded, long-run heat and battery untested,
Wi-Fi uses a fallback hardware address.
