#!/usr/bin/env bash
# clocks.sh: whether jetson_clocks has locked the board's clocks, which lasts until a reboot and changes every
# measurement. Locked: the CPU floor equals its maximum (1734000 kHz) and the GPU floor its (998400000 Hz). At
# L4T R32.7.6's defaults the CPU floor moves by itself between 102000 and 1200000 kHz, and the GPU's is 76800000 Hz.
. "$(dirname "$0")/common.sh"
board 'cpu=/sys/devices/system/cpu/cpu0/cpufreq gpu=/sys/class/devfreq/57000000.gpu
cmin=$(cat $cpu/scaling_min_freq) cmax=$(cat $cpu/scaling_max_freq) gmin=$(cat $gpu/min_freq) gmax=$(cat $gpu/max_freq)
echo "CPU floor $cmin of $cmax kHz, GPU floor $gmin of $gmax Hz, $(uptime -p)"
if [ "$cmin" = "$cmax" ] || [ "$gmin" = "$gmax" ]; then echo "LOCKED (jetson_clocks): reboot for default clocks"; else echo "default clocks"; fi'
