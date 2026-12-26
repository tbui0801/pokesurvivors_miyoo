#!/bin/sh
cd "$(dirname "$0")" || exit 1
GOV=/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
OLD=$(cat $GOV 2>/dev/null)
echo performance > $GOV 2>/dev/null
chmod +x ./pokesurvivor ./snd_helper 2>/dev/null
# Picture upside down? Add PS_ROTATE=0 before ./pokesurvivor
./pokesurvivor > log.txt 2>&1
echo "exit code $?" >> log.txt
[ -n "$OLD" ] && echo "$OLD" > $GOV 2>/dev/null
sync
