#!/bin/sh
unshare -r -n --map-auto chroot ~/Projects/claude-s62/build/cc.A6Txtb /usr/bin/env PATH=/usr/bin:/bin sh -c "cd /ui && timeout ${2:-500} ./t; echo exit \$?" > "$1" 2>&1
