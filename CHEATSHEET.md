# AltOS command cheat sheet

Copy and paste these one at a time. Lines marked ⚠️ change the phone or restart something: only run them when you mean to.

## Safety rules (always)

- **Never** write the protected partitions: `modemst1/2`, `fsg`, `fsc`, `persist`, `devinfo`, `sec` or any bootloader
  partition. They hold the IMEI and modem identity and cannot be replaced. No `dd`, `mkfs` or `fastboot flash` to them.
- **Never** boot stock Android while AltOS is installed (it tries to wipe userdata). If a recovery screen appears, choose nothing.
- **Never** upload, share or commit `backup/`, `keys/`, `/rmtfs`, the PIN file, the Wi-Fi config or any sign-in files.
- Don't `apk add` compilers or `-dev` packages on the phone: it can break SSH.
- Before replacing a working program on the phone, keep a copy as `NAME.good` (the install scripts do this for you).

---

## 1. On the PC

Open a terminal and start here every time:

```sh
cd ~/Projects/claude-s62
```

### Get the latest code

| Command | What it does |
|---|---|
| `git pull` | Downloads the newest version of the repository. |
| `git status` | Shows which files you changed locally. |

### Build (cross-compiles on the PC, nothing touches the phone)

| Command | What it does |
|---|---|
| `unshare -r --map-auto sh tools/mkbins.sh` | Builds altos-term, altos-jail, Texts/SMS/MMS and the photo viewer into `build/bin/`. |
| `PATH=$HOME/.cargo/bin:$PATH unshare -r --map-auto sh tools/mkspotify.sh` | Builds Spotify into `build/altos-spotify.tgz` (slow the first time). |

### Test (run these before installing a change)

| Command | What it does |
|---|---|
| `unshare -r --map-auto sh tools/uitest.sh build/cc.A6Txtb` | Builds the screen/home/lock-screen tests. |
| `sh tools/runui.sh build/ui.log 900` then `tail build/ui.log` | Runs those tests; the end of the log shows the result. |
| `python3 os/calls/test_phoned.py $(mktemp -d)` | Tests the call program against a pretend modem. |
| `python3 os/sms/test_mms.py $(mktemp -d)` | Tests picture/group messages against a pretend carrier. |
| `python3 os/photo/test_photo.py $(mktemp -d)` | Tests the photo viewer with thousands of broken images. |

### Talk to the phone (USB cable plugged in)

| Command | What it does |
|---|---|
| `sh tools/ssh.sh` | Opens a shell on the phone. Type `exit` to leave. |
| `sh tools/ssh.sh 'COMMAND'` | Runs one command on the phone, e.g. `sh tools/ssh.sh 'phone list'`. |
| `sh tools/screen.sh` | Shows the phone's screen (its tmux session) in your terminal. Leave with **Ctrl+B** then **D**. |
| `sh tools/health.sh` | One-shot health report: uptime, running services, memory, temperature. |
| `sh tools/wifi.sh` | Opens the phone's Wi-Fi picker to join a network. |
| `sh tools/spotify-login.sh` | Signs the phone's Spotify in (open the Spotify tile first; run it twice the first time). |

"AltOS USB interface not found" means the cable is unplugged or the phone is still starting.

### Install and restart ⚠️

| Command | What it does |
|---|---|
| ⚠️ `sh tools/install.sh` | Installs Spotify and Texts/SMS/MMS from `build/`. Keeps old copies as `.good`. Does not reboot. |
| ⚠️ `sh tools/install-cheat.sh` | Installs this cheat sheet on the phone (the Cheat sheet tile) and the altos-term that shows it. Does not reboot. |
| ⚠️ `sh tools/install-maps.sh` | Installs Maps (the tile that replaced Spotify): altos-term, the tile helper jail `/opt/altos-maps`, `altos-gps`. Does not reboot. |
| ⚠️ `sh tools/install-photo.sh` | Installs the photo viewer, new Texts and new altos-term. Does not reboot. |
| ⚠️ `sh tools/ssh.sh /usr/sbin/altos-reboot` | Cleanly restarts the phone. New installs take effect after this. |
| ⚠️ `sh tools/ssh.sh 'altos-reboot bootloader'` | Restarts into fastboot mode. |
| `fastboot getvar slot-successful:b` | Read-only check after any flash: it must say `yes`, or the phone will fall back to Android. |

After a reboot, check: `sh tools/ssh.sh 'phone list; dmesg | grep altos-audio:'`

Don't run `tools/backup.sh`, `mkinstall.sh`, `ramboot.sh`, `rebuild-boot.sh` or `gptplan.py` on your own: they talk to
Android or the boot partitions. Ask Claude first.

---

## 2. On the phone (after `sh tools/ssh.sh`)

### Look around

| Command | What it does |
|---|---|
| `tmux list-windows -t main` | Lists the open apps (windows): `0` is Claude, then `texts`, `youtube`, `spotify`, `shell`, `wifi`. |
| `ps` | Lists every running program. |
| `pidof altos-phoned` | Shows the process number of a program (empty = not running). |
| `free -m` | Shows memory use. |
| `cat /sys/class/thermal/thermal_zone*/temp` | CPU temperatures in thousandths of °C (stop heavy work above 60000). |
| `ip -br addr` | Shows network connections (`wlan0` Wi-Fi, `rmnet_data0` mobile data). |

### Logs

| Command | What it does |
|---|---|
| `tail -n 30 /var/log/altos-mms.log` | Picture/group message downloads and sends. |
| `tail -n 30 /var/log/altos-sms.log` | Text message listener. |
| `tail -n 30 /var/log/altos-phone.log` | Call service. |
| `tail -n 30 /var/lib/altos/calls` | Call history. |
| `tail -n 30 /var/log/altos-data.log` | Mobile data. |
| `tail -n 30 /var/log/altos-wifi.log` | Wi-Fi start-up. |
| `cat /var/log/altos-rc.log` | System start-up. |
| `dmesg \| tail -n 40` | Kernel messages (hardware, drivers). |
| `tail -f FILE` | Follows a log live; stop with **Ctrl+C**. |

### Texts, pictures and calls

| Command | What it does |
|---|---|
| `sms` | Shows the last 20 texts (`sms 50` shows 50). Picture messages list their file paths. |
| `sms send NUMBER your message` | ⚠️ Sends a text. |
| `sms send NUMBER,NUMBER your message` | ⚠️ Sends a group text. |
| `mms send NUMBER -m 'caption' photo.jpg` | ⚠️ Sends a picture (JPEG, PNG or GIF). |
| `mms fetch` | Retries downloading picture messages that are waiting. |
| `sms home` | Says whether you are on your home network (nothing sends while roaming). |
| `phone list` | Shows call state. |
| `phone dial NUMBER` | ⚠️ Places a call (emergency numbers are refused). |
| `phone answer` / `phone end` | Answers or hangs up. |
| `phone mute on` / `phone mute off` | Mutes or unmutes your microphone. |

### Close or restart apps and services ⚠️

Closing a window is safe; the home screen tile opens it again.

| Command | What it does |
|---|---|
| ⚠️ `tmux kill-window -t main:spotify` | Closes Spotify. |
| ⚠️ `tmux kill-window -t main:youtube` | Closes YouTube. |
| ⚠️ `tmux kill-window -t main:texts` | Closes Texts. |
| ⚠️ `tmux kill-window -t main:shell` | Closes the Terminal app. |
| ⚠️ `tmux kill-window -t main:0` | Closes Claude; the Claude tile starts it again. |
| ⚠️ `kill $(pidof altos-phoned)` | Restarts the call service (it comes back by itself in 5 s). Drops any call in progress. |
| ⚠️ `kill $(pidof altos-sms)` | Restarts the text listener (it comes back by itself). |
| ⚠️ `/usr/sbin/altos-reboot` | Cleanly restarts the phone. |

**Don't** kill `altos-term`, `altos-ui`, `tmux`, `dropbear` or `rmtfs`. If the screen or touch freezes, reboot with
`/usr/sbin/altos-reboot` instead. SSH keeps working while the screen is stuck.

### Off switches ⚠️

`touch` turns a feature off at the next start; `mv FILE FILE.was` turns it back on.

| File | Turns off |
|---|---|
| `/etc/altos/phone-off` | Calls |
| `/etc/altos/sms-off` | Text listener |
| `/etc/altos/mms-off` | Picture message downloads |
| `/etc/altos/data-off` | Mobile data |
| `/etc/altos/no-audio` | Speaker start-up |

### Undo an install ⚠️

Each installed program keeps its previous version as `.good`. To go back, e.g. for Texts:

```sh
cp /usr/bin/altos-texts.good /usr/bin/altos-texts.new && mv /usr/bin/altos-texts.new /usr/bin/altos-texts && sync
```

Then reboot with `/usr/sbin/altos-reboot`.

### Never on the phone

- No `dd`, `mkfs` or partition tools, and nothing that writes `/dev/mmcblk0`.
- Don't read, print or delete `/etc/altos/pin` or anything in `/rmtfs`.
- Don't run `texts-on` or `texts-off` (they install old builds).
- Avoid `rm`: move files aside with `mv` instead.
