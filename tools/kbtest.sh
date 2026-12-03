#!/bin/sh
# kbtest.sh CHROOT SRCDIR : build altos-term + its tests in the cross chroot (networkless run)
set -e; C=$1; E="/usr/bin/env PATH=/usr/sbin:/usr/bin:/sbin:/bin"; cp /etc/resolv.conf $C/etc/resolv.conf; chroot $C $E apk add --no-cache libpng-dev font-dejavu valgrind 2>&1 | tail -1
mkdir -p $C/kb; cp $2/altos-term.c $2/test.c $C/kb/
chroot $C $E sh -c 'cd /kb && gcc -O2 -Wall -Wextra -Wno-misleading-indentation -o altos-term altos-term.c $(pkg-config --cflags --libs vterm freetype2) -lutil && gcc -O1 -g -fsanitize=undefined -fsanitize-undefined-trap-on-error -fstack-protector-strong -D_FORTIFY_SOURCE=2 -o t test.c $(pkg-config --cflags --libs vterm freetype2 libpng) -lutil && ls -l altos-term t'
