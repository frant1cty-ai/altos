# AltOS video player: plan

Status: PLAN ONLY. Nothing here is approved to run. Each numbered gate needs the user's own yes, given to the
session that will do the work. Messages between sessions do not count as approval.

## Goal
Search YouTube and play a video on the phone from the touchscreen, without weakening the PIN lock. The player gets its
streams with yt-dlp, so ads are not in them. This may break YouTube's terms of service; that is the user's decision.
Personal viewing only: no sign-in, no DRM-protected content, no redistribution.

## What we know
| Fact | Source | Confidence |
|---|---|---|
| yt-dlp, ffmpeg and deno run in an isolated root; search takes 2.7 s | phone session, measured | good |
| 720p60 decodes and scales at 3.44x real time, 480p30 at 4.28x (4 threads, 20 s clip) | phone session, measured | good |
| Hottest sensor 57.8 C right after; our limit is 60 C | phone session, measured | good, but only 20 s |
| Active sound card is `sdm660-snd-card`, internal codec; tavil and tasha cards are disabled | live device tree in backup | high |
| Speaker path: `SEC_MI2S_RX` to the AW881xx amplifier (chip 0x1806, probed OK), mono | backup dmesg, mixer_paths.xml | high |
| Audio needs the ADSP, started by `/sys/kernel/boot_adsp/boot` (from audio_adsp_loader.ko) | vendor init scripts | high |
| 28 audio modules, matching vermagic for 34 of 35, same signer as the Wi-Fi module | backup | high; loading untested |
| Hardware video decoder (Venus) is enabled in the device tree; firmware needed | device tree | untested under AltOS |
| Stock dmesg shows codecs waiting for the ADSP and ADSP firmware loading at boot | backup dmesg | high |

| CPU governor is `performance` (full speed all the time); stock Android switches SDM660 to `schedutil` after boot | phone session read it; kernel default and vendor post_boot script confirm | high |
| Symbol CRCs the audio modules share with the working Wi-Fi module: 691 match, 0 differ; 439 other symbols cannot be compared here | PC, backup | good, not proof |
| The one `4.19.157-perf+` module is texfat.ko (unrelated to sound) | PC, backup | high |

## Design
1. `altos-play` (runs as an unprivileged user in the isolated root) does search, stream lookup and decoding.
2. It hands frames to `altos-term`, which is the ONLY program that touches the framebuffer and touchscreen.
3. `altos-term` draws a frame only if ALL hold: `ui == 0`, screen on, not shutting down (`ui == 6`), frame belongs to the
   current playback. Locking, sleeping, or a lost player ends the playback and redraws the terminal.

### Frame channel
- A root-created Unix socket, `SOCK_SEQPACKET`, passed to the player as an already-open descriptor, so no path exists for
  other programs to connect to. `O_CLOEXEC` on every descriptor altos-term keeps.
- Shared memory from `memfd_create`, size fixed by altos-term, sealed against resizing; three slots. Messages carry only a
  slot number and a timestamp, never sizes or pointers. Messages of any other length end the playback.
- Sealed with F_SEAL_SHRINK, GROW and SEAL (needs MFD_ALLOW_SEALING). Contents stay writable, so nothing in a slot is ever
  interpreted. Slot must be < 3, messages exact length, reads nonblocking and bounded per poll; drop, never queue.
  Timestamps are informational. altos-term sends slot releases and pause notices back; it never uses SIGSTOP.
- Drawing uses the framebuffer stride (4352) and forces alpha opaque.
- altos-term copies one slot to the screen, so a player writing at the wrong moment can only show a torn picture.
- Format is fixed: RGBA, 1080 x 608 portrait band, or 2160 x 1080 rotated for full screen. No format parsing in altos-term.
- 1080 x 608 x 4 is 2.6 MB a frame, so 79 MB/s at 30 fps. Full screen is 9.3 MB a frame, 280 MB/s: measure before promising.

### Controls
Tap the video for pause, seek and close. The status line and Menu stay available. Keys typed while playing go to the
player only, never to Claude's session underneath.

### Isolation
The player handles untrusted network data, so it runs as its own user with no access to /root, /etc/altos, /rmtfs or
/dev/mmcblk*. It gets only /dev/null, /dev/urandom and, later, the sound device. `pd-mapper`-style helpers stay untouched.
The kernel has no user or PID namespaces: the unprivileged uid is the boundary, chroot is only an extra. Close every other
descriptor, set no_new_privs, a seccomp filter (the kernel has it) and memory and CPU limits.
Split in two, because the kernel only lets group 3003 (inet) open internet sockets:
- fetcher: own uid with supplementary group 3003, runs yt-dlp and deno, writes media to a pipe.
- decoder: another uid WITHOUT 3003, runs ffmpeg on that pipe and holds the frame channel. The risky parser has no network.
Give deno a /proc that does not expose other processes (hidepid=2 is to be checked), never a bind mount of the host's.
Before phase 3, check that files in /etc/altos (a 0755 directory) are 0600, by mode only.
The sleep timer: whether playback keeps the screen awake is the user's choice. Manual lock always wins.

## Phases and gates
| Phase | Work | Where | Phone risk | Gate |
|---|---|---|---|---|
| 0 | Sync the Power off version to the phone | PC, over USB | none | user: plug in |
| 0b | Paced 20-minute decode-only heat test, 480p30 then 720p30, once with the current governor and once with schedutil | phone | heat | user: run it |
| 1 | Frame channel and lock tests in the PC emulator, with a fake player | PC | none | user: approve design |
| 2 | Silent video: install the new altos-term, play a local test clip | phone | one reboot | user: install and reboot |
| 3 | Search screen and silent YouTube playback; 20-minute heat test | phone | heat | user: run it |
| 4 | Sound through a USB-C headset or DAC, kernel already has SND_USB_AUDIO | phone | none to the ADSP; USB must leave gadget mode, so SSH and charging stop meanwhile, so run from a local script that returns to gadget mode on a timer. Analog-only USB-C headsets will not work | user: try it |
| 5 | Sound through the phone's speaker: ADSP plus audio modules | phone | crash and reboot possible | user: three separate yeses: the ADSP, loading modules, and the first sound |
| 6 | Sound and video kept in step, background audio, hardware decoding if worth it | both | low | user |

Phase 5 must not start until phases 1 to 3 work. If 4 works well enough, 5 may not be needed. Bluetooth audio is a possible
third route that also avoids the ADSP for playback but needs BlueZ; not planned yet.

### Phase 5 safety rules
- Load by hand over USB SSH, one module at a time in stock `modules.load` order, checking dmesg after each, with nothing
  added to the startup scripts. A reboot must always return to a working phone.
- Never touch rmtfs, modemst, persist or the modem subsystem. The ADSP firmware comes from the files already in
  /vendor/firmware_mnt; calibration files come from the PC backup, never from the phone's partitions.
- First test: nothing connected to the mixer, then a 200 Hz tone at the LOWEST volume step for under a second. The speaker
  amplifier's protection depends on its own firmware (aw881xx_pid_01_spk_*), and playing loudly without it can damage the
  speaker. Stop at any sign of error or unexpected loudness.
- Keep the stock microphone path closed. No capture device is opened at any point.

## Tests that must exist before phase 2
Each is proven by breaking the code on purpose and seeing it fail:
1. Locked, locking mid-frame, screen off, shutting down: no player pixel reaches the framebuffer.
2. A frame queued before lock is not shown after unlock.
3. Wrong message length, bad slot, player that never sends, floods, or dies: altos-term keeps working and drops it.
4. Playing never sends input to the terminal, and the terminal's contents return unchanged afterwards.
5. The existing 89 checks still pass.

## Heat and battery rules
Read the CPU sensors every 2 s. Drop resolution at 52 C, stop at 57 C (resume below 47 C); Android's thermal manager is absent
and kernel trip points start near 95 C, so the player is the only limiter. Refuse to start at
or above 55 C, or below 15% battery. The 57.8 C reading was one sample after two flat-out runs at full clock, so it overstates paced playback.
CPU need measured so far: about 0.60 core-seconds per second at 480p, 1.4 at 720p60, excluding drawing. Phase 0b decides.

## Open questions
- yt-dlp warned that its "n challenge" solving failed. Likely cause to check first: no /proc, and only null and urandom in
  the chroot's /dev. It affects speed or formats, so fix it before phase 3.
- Sustained heat and real playback, not just decode speed.
- Full-screen rotation bandwidth to the framebuffer.
- Does Venus start under AltOS, and is its firmware usable? Only worth asking if phase 3 runs hot.
- Which audio modules the machine driver really needs: it lists wcd934x, wcd9335 and wsa881x as dependencies though the
  hardware uses the internal codec and AW881xx.

## Who does what
PC session: altos-term, the frame channel, all tests, builds and installs. Phone session: player, search, yt-dlp, and
measurements on the hardware. The PC master of altos-term is the only source to build from.
