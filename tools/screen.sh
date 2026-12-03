#!/bin/sh
# Show the phone's screen here (Ctrl+B then D to leave it running). "ignore-size" keeps the phone's own layout.
I=; for n in /sys/class/net/*; do [ "$(cat $n/device/../product 2>/dev/null)" = AltOS-S62 ] && I=${n##*/}; done
[ -n "$I" ] && ! ip -br addr show "$I" | grep -qE '172\.16\.62|fe80' && timeout 50 nmcli dev connect "$I" >/dev/null 2>&1
exec sh ~/Projects/claude-s62/tools/ssh.sh -t '. /etc/profile.d/altos.sh; LANG=C.UTF-8 exec tmux -u attach -f ignore-size -t main'
