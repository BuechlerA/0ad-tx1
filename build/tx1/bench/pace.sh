#!/bin/sh
# pace.sh <tag|installed> <1ai|2ai> <seconds>: runs on the board (measure.sh copies it there). Starts an Acropolis
# Bay match on the HDMI screen (:0), waits <seconds> of play, stops it and prints the display intervals.
bin="$1"; match="$2"; secs="$3"; tag="$bin-$match-$secs"
export DISPLAY=:0 XAUTHORITY=/run/user/1000/gdm/Xauthority XDG_RUNTIME_DIR=/run/user/1000
export PULSE_SINK=alsa_output.platform-70030000.hda.hdmi-stereo
case "$match" in
  1ai) players="-autostart-ai=2:petra -autostart-player=1" ;;
  2ai) players="-autostart-ai=1:petra -autostart-ai=2:petra -autostart-player=-1" ;;
  *) echo "match: 1ai or 2ai" >&2; exit 1 ;;
esac
if [ "$bin" = installed ]; then
  cmd="/usr/games/0ad"
else
  [ -x "/tmp/pyro-$bin" ] || { echo "no /tmp/pyro-$bin: run deploy.sh $bin" >&2; exit 1; }
  # As the 0ad launcher does, plus pacing.log.
  export __GL_THREADED_OPTIMIZATIONS=1
  cmd="/tmp/pyro-$bin -conf=pacing.log:true"
fi
pkill -KILL -f '^/(usr/games/pyrogenesis|tmp/pyro)'; sleep 2
xscreensaver-command -deactivate >/dev/null 2>&1
rm -f "/tmp/disp-$tag.txt"
# shellcheck disable=SC2086
setsid stdbuf -oL -eL $cmd -autostart="skirmishes/acropolis_bay_2p" $players -conf=overlay.fps:true \
  -conf=pacing.displaylog:"/tmp/disp-$tag.txt" > "/tmp/0ad-$tag.log" 2>&1 < /dev/null &
i=0; until grep -q "GAME STARTED" "/tmp/0ad-$tag.log" || [ $i -gt 120 ]; do i=$((i+1)); sleep 1; done
sleep "$secs"
rm -f "/tmp/shot-$tag.png"; scrot "/tmp/shot-$tag.png" 2>/dev/null
pkill -KILL -f '^/(usr/games/pyrogenesis|tmp/pyro)'; sleep 1
gmin=$(cat /sys/class/devfreq/57000000.gpu/min_freq); gmax=$(cat /sys/class/devfreq/57000000.gpu/max_freq)
if [ "$gmin" = "$gmax" ]; then echo "clocks: LOCKED by jetson_clocks (GPU floor $gmin)"; else echo "clocks: default (GPU floor $gmin Hz)"; fi
grep -o "Frame pacing[^<]*" ~/.config/0ad/logs/mainlog.html
grep "By update" "/tmp/0ad-$tag.log" | tail -1 | tr ';' '\n' | grep late
python3 /tmp/0ad-bench/dispstats.py "/tmp/disp-$tag.txt"
echo "log /tmp/0ad-$tag.log, display log /tmp/disp-$tag.txt, screenshot /tmp/shot-$tag.png"
