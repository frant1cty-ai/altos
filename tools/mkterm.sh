#!/bin/sh
set -e; C=$1; mkdir -p $C/src; cp os/altos-term.c os/altos-video.h os/contacts.h os/altos-logo.h $C/src/
chroot $C /usr/bin/env PATH=/usr/bin:/bin sh -c 'cd /src && gcc -O2 -Wall -Wextra -Wno-misleading-indentation -o altos-term altos-term.c $(pkg-config --cflags --libs vterm freetype2) -lutil && ldd altos-term'
