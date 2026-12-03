#!/bin/sh
# ramboot.sh IMG : from Android or AltOS, get to fastboot and boot IMG from RAM (writes nothing to boot partitions)
P=~/Android/Sdk/platform-tools
if [ -z "$($P/fastboot devices)" ]; then
  [ "$($P/adb get-state 2>/dev/null)" = device ] || timeout 12 sh ~/Projects/claude-s62/tools/ssh.sh 'sync; (sleep 1; reboot -f) >/dev/null 2>&1 </dev/null &' 
  timeout 150 $P/adb wait-for-device || { echo "no adb"; exit 1; }
  [ "$($P/adb shell getprop ro.product.model | tr -d '\r')" = S62 ] || { echo "not the S62"; exit 1; }
  $P/adb reboot bootloader; i=0; while [ $i -lt 40 ] && [ -z "$($P/fastboot devices)" ]; do sleep 2; i=$((i+1)); done
fi
timeout 60 $P/fastboot boot "$1" 2>&1 | tail -1
