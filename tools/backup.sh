#!/bin/bash
# Read-only dump of every partition except userdata; verifies sha256 on both ends.
A=~/Android/Sdk/platform-tools/adb; B=~/Projects/claude-s62/backup
umask 077; mkdir -p $B/parts; cd $B || exit 1
$A exec-out 'cd /sys/firmware/devicetree/base && tar -cf - .' > dt.tar
$A exec-out 'cat /sys/firmware/fdt' > live.dtb; $A exec-out 'cat /proc/cmdline' > cmdline.txt; $A exec-out dmesg > dmesg.txt
$A exec-out 'cat /proc/partitions' > partitions.txt
$A exec-out 'dd if=/dev/block/mmcblk0 bs=512 count=34 2>/dev/null' > gpt-head.bin
for i in /vendor/firmware_mnt /vendor/firmware /vendor/lib/modules; do $A exec-out "tar -chf - $i 2>/dev/null" > "fw$(echo $i | tr / _).tar"; done
ok=0; bad=0
while read -r n d; do
 case $n in userdata|mmcblk0|rawdump|logdump) continue;; esac
 $A exec-out "cat $d" > parts/$n.img
 l=$(sha256sum < parts/$n.img | cut -c1-64); r=$($A shell "sha256sum $d" </dev/null | cut -c1-64)
 if [ "$l" = "$r" ]; then ok=$((ok+1)); echo "$l  parts/$n.img" >> SHA256SUMS; else bad=$((bad+1)); echo "MISMATCH $n"; fi
done < <($A shell 'cd /dev/block/by-name && for f in *; do echo $f $(readlink $f); done' </dev/null | tr -d '\r')
echo "verified $ok, mismatched $bad"; ls -l *.tar live.dtb cmdline.txt dmesg.txt gpt-head.bin; du -sh .
