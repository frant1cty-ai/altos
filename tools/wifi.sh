#!/bin/sh
# ssh to AltOS over USB. Finds the interface by USB product name; peer by IPv6 all-nodes ping.
K=~/Projects/claude-s62/keys
for n in /sys/class/net/*; do case "$(cat $n/device/../product 2>/dev/null)" in AltOS-S62|ClaudeOS-S62) true;; *) false;; esac && IF=${n##*/}; done
[ -n "$IF" ] || { echo "AltOS USB interface not found" >&2; exit 1; }
own=$(ip -6 -o addr show dev $IF scope link | awk '{print $4}' | cut -d/ -f1)
peer=$(ping -6 -c2 -W1 ff02::1%$IF 2>/dev/null | grep -oE 'fe80:[0-9a-f:]+' | sed 's/:$//' | sort -u | grep -vxF "$own" | head -1)
[ -n "$peer" ] && T="$peer%$IF" || T=172.16.62.1
exec ssh -t -F /dev/null -i $K/id_ed25519 -o IdentitiesOnly=yes -o ConnectTimeout=8 -o ServerAliveInterval=5 -o ServerAliveCountMax=3 -o StrictHostKeyChecking=yes -o HostKeyAlias=claude-s62 -o UserKnownHostsFile=$K/known_hosts "root@$T" /usr/sbin/wifi-connect
