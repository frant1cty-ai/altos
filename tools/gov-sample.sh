#!/bin/sh
# gov-sample.sh SECONDS : read-only averages of CPU temp, clocks, battery and load (runs on the phone)
n=0; T=0; A=0; B=0; M=0; F0=0; F4=0; I=0; e=$(($(date +%s)+$1)); u0=$(awk '/^cpu /{print $2+$3+$4+$7+$8, $5+$6}' /proc/stat)
while [ $(date +%s) -lt $e ]; do t=0; for z in /sys/class/thermal/thermal_zone*; do case "$(cat $z/type)" in cpu*-usr) x=$(cat $z/temp); [ $x -gt $t ] && t=$x;; esac; done
  b=$(cat /sys/class/power_supply/battery/temp); c=$(cat /sys/class/power_supply/battery/current_now); set -- $1; f0=$(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq); f4=$(cat /sys/devices/system/cpu/cpu4/cpufreq/scaling_cur_freq)
  n=$((n+1)); T=$((T+t)); B=$((B+b)); I=$((I+c)); F0=$((F0+f0/1000)); F4=$((F4+f4/1000)); [ $t -gt $M ] && M=$t; sleep 2; done
u1=$(awk '/^cpu /{print $2+$3+$4+$7+$8, $5+$6}' /proc/stat); echo "samples $n hottest-avg $((T/n)) max $M batt-avg $((B/n)) current-avg $((I/n)) MHz-little $((F0/n)) MHz-big $((F4/n)) busy $(echo $u0 $u1 | awk '{printf "%.1f%%",100*($3-$1)/(($3-$1)+($4-$2))}') cap $(cat /sys/class/power_supply/battery/capacity) load $(cut -d' ' -f1 /proc/loadavg)"
