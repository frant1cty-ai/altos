#!/bin/bash
# downtest.sh SCRIPT|old : run busybox init as PID 1 of its own pid+mount namespace on a tmpfs root, power it off, report.
cd ~/Projects/claude-s62; W=$(mktemp -d build/dt.XXXX); export W=$PWD/$W MODE=$1 SYS=$PWD/$(ls -d build/rootfs.cayzPa)
timeout 60 unshare -r --map-auto -m -p -f --kill-child bash -c '
mount --make-rprivate /; mkdir -p $W/r $W/dev; mount -t tmpfs tmpfs $W/r; chmod 755 $W/r; mkdir -p $W/r/{bin,sbin,usr/sbin,usr/bin,lib,proc,dev,etc,tmp,rmtfs,var/log,sys,run}; mount -t tmpfs -o mode=755 tmpfs $W/r/dev; mount -t tmpfs tmpfs $W/r/run
cp -a $SYS/bin/. $W/r/bin/; cp -a $SYS/lib/. $W/r/lib/; cp -a $SYS/sbin/. $W/r/sbin/ 2>/dev/null; cp -a $SYS/usr/bin/. $W/r/usr/bin/ 2>/dev/null; mount -t proc proc $W/r/proc; : > $W/dev/kmsg 2>/dev/null; touch $W/fakesysrq; mount --bind $W/fakesysrq $W/r/proc/sysrq-trigger; touch $W/r/dev/{null,subsys_modem,kmsg,console}; mount --bind /dev/null $W/r/dev/null; touch $W/log; mount --bind $W/log $W/r/dev/kmsg
printf "#!/bin/sh\nexec >>/var/log/rc.log 2>&1\n(exec 4<>/rmtfs/fs1; while :; do sleep 1; done) &\n(exec 3</dev/subsys_modem >/run/m.log 2>&1; while :; do sleep 60; done) &\n(trap \"\" TERM HUP INT; exec 5>/var/log/stubborn; while :; do sleep 1; done) &\n( sleep 4; kill -\${SIG:-USR2} 1 ) &\n" > $W/r/usr/sbin/rc; touch $W/r/rmtfs/fs1
printf "#!/bin/sh\nexec 6>>/var/log/ui; echo \"ui start\" >> /dev/kmsg; while :; do sleep 1; done\n" > $W/r/usr/sbin/ui
if [ $MODE = old ]; then printf "#!/bin/sh\n/bin/umount -a -r; (umount -a -r; mount -o remount,ro / && echo old: root read-only || echo old: root STILL WRITABLE) >> /dev/kmsg 2>/dev/null\n" > $W/r/usr/sbin/down; else cp $MODE $W/r/usr/sbin/down; fi
chmod 755 $W/r/usr/sbin/*; printf "::sysinit:/usr/sbin/rc\n::respawn:/usr/sbin/ui\n::shutdown:/usr/sbin/down\n" > $W/r/etc/inittab
exec chroot $W/r /bin/busybox init' > $W/out 2>&1; echo "[$1] exit $?"; cat $W/log
