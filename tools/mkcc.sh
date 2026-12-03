#!/bin/sh
set -e; C=$1; cd "$(dirname "$0")/.."; tar -xpzf downloads/alpine/alpine-minirootfs-3.24.4-aarch64.tar.gz -C "$C"; cp /etc/resolv.conf "$C/etc/resolv.conf"
chroot "$C" /sbin/apk add --no-cache gcc musl-dev linux-headers | tail -2
