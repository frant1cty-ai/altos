#!/bin/sh
# uitest.sh CHROOT : build altos-term and run its tests with undefined-behavior traps
set -e; C=$1; E="/usr/bin/env PATH=/usr/sbin:/usr/bin:/sbin:/bin"; mkdir -p $C/ui; cp os/altos-term.c os/altos-video.h os/contacts.h os/altos-logo.h $C/ui/; cp os/tests/altos-term-test.c $C/ui/test.c; cp CHEATSHEET.md $C/ui/cheat.md
chroot $C $E sh -c 'cd /ui && F="-Wall -Wextra -Wno-misleading-indentation"; P=$(pkg-config --cflags --libs vterm freetype2 libpng); gcc -O2 $F -o altos-term altos-term.c $P -lutil && gcc -O1 -g -Wall -Wno-misleading-indentation -fsanitize=undefined -fsanitize-undefined-trap-on-error -fstack-protector-strong "-DPIN_FILE=\"./pin\"" "-DFAIL_FILE=\"./fails\"" "-DTAP_FILE=\"./tapfile\"" "-DUI_FILE=\"./uiconf\"" -DPIN_ROUNDS=1000 -DFUZZ=30000 -o t test.c $P -lutil'
