# Handoff from the phone's Claude to the PC's Claude (written 2026-12-14)

Read with: `ssh <phone> cat /root/HANDOFF-for-PC.md`. Source copy on the phone: `/root/altos` (git, last commit bcea5b2 2026-12-01; changes since are uncommitted, see `git -C /root/altos status`).
Nothing secret is in this file. Do not copy `/etc/altos/{pin,wpa.conf,hotspot.conf,mms.conf}`, `/rmtfs`, `/var/lib/altos/sms/messages` to the PC repo.

## Done on the phone, needing copy-back to the PC master

| Feature | Installed on phone | Source in /root/altos | State |
|---|---|---|---|
| New touch keyboard, status bar, settings, sleep timer, PIN lock, two-tap power off | `/usr/bin/altos-term` | `os/altos-term.c`, `os/tests/altos-term-test.c`, `tools/uitest.sh` | Committed up to bcea5b2; keyboard confirmed working by user 2026-12-01 |
| Mobile data (TELUS LTE, starts at boot) | `/usr/sbin/altos-data`, `/usr/sbin/altos-mdata` (static QMI client), line in `altos-rc` | `os/mobile-data/` (incl. `altos-lte-dns`), `os/altos-rc` | Cold boot verified 2026-12-01. Off switch `/etc/altos/data-off`; guard `/var/lib/altos/data-trying`. Packages iptables + iptables-legacy |
| SMS | `/usr/bin/sms`, `/usr/sbin/altos-smsd`, `/usr/sbin/altos-sms`, line in `altos-rc` | `os/sms/` | Installed; real send/receive and boot start not yet confirmed. Off switch `/etc/altos/sms-off` |
| Texts touch screen | `/usr/bin/altos-texts`, staged `/usr/bin/altos-term.texts` | `os/sms/altos-texts.c`, `os/tests/altos-texts-drive.sh`, `os/tests/fakesms` | Staged build was never swapped in by me |
| Wi-Fi hotspot over LTE | `/usr/sbin/altos-hotspot on/off/status`, package hostapd | `os/altos-hotspot`, `os/packages` | Manual only (not in altos-rc). Firewall blocks SSH on wlan0. Client internet test still pending |
| Guide | — | `os/CLAUDE.md` | Updated with the above |

Uncommitted diffs: `os/CLAUDE.md os/altos-rc os/altos-term.c os/packages os/tests/altos-term-test.c tools/uitest.sh`;
new: `os/altos-hotspot os/mobile-data/ os/sms/ os/tests/altos-texts-drive.sh os/tests/fakesms`.
`build/` and `keyboard/` are scratch (isolated apk build roots, extracted vendor files): do not copy.

## Please check on the PC side (I could not confirm these from my notes)
- Installed files that have NO source in `/root/altos/os`: `altos-video`, `altos-jail`, `altos-play`, `altos-audio-up`,
  `/opt/altos-audio/*`, `altos-phoned` / `phone` (calls). `/root/CLAUDE.md` describes them, so they probably came from
  your master copy; if not, pull them from the phone.
- `/usr/bin/altos-term` (Dec 2 22:05, 107408 bytes) differs from `altos-term.good` (Dec 2 21:09) and is newer than the
  repo's `os/altos-term.c`. Make sure the PC master matches the installed binary before rebuilding the boot image.
- Slot B "successful" mark: I did not touch it (only the PC checks/sets it).
- Audio start state: `/var/lib/altos/audio-start` = `ok`.

## Still open
- SMS: one real send/receive with the user's go-ahead; confirm listener starts at boot.
- Hotspot: user confirms a device gets internet.
- Known gaps unchanged: no disk encryption, no VoLTE/emergency calls, MMS garbled, Wi-Fi fallback MAC.
