#!/bin/sh
# pace.sh <tag|installed> <1ai|2ai> <seconds>: runs on the board (measure.sh copies it there). Starts an Acropolis
# Bay match on the HDMI screen (:0), waits <seconds> of play, stops it and prints the display intervals.
# <tag>: a 0.28 build in $BOARD_ROOT/binaries/system-<tag> (deploy.sh), run with a home of its own under
# $BOARD_ROOT/home; "installed": the A25b package.
bin="$1"; match="$2"; secs="$3"; tag="$bin-$match-$secs"
export DISPLAY=:0 XAUTHORITY=/run/user/1000/gdm/Xauthority XDG_RUNTIME_DIR=/run/user/1000
export PULSE_SINK=alsa_output.platform-70030000.hda.hdmi-stereo
case "$match" in
  1ai) players="-autostart-ai=2:petra -autostart-player=1" ;;
  2ai) players="-autostart-ai=1:petra -autostart-ai=2:petra -autostart-player=-1" ;;
  *) echo "match: 1ai or 2ai" >&2; exit 1 ;;
esac
BOARD_ROOT="${BOARD_ROOT:-/data/0ad-0.28}"
logdir="$HOME/.config/0ad/logs"
if [ "$bin" = installed ]; then
  cmd="/usr/games/0ad"
else
  exe="$BOARD_ROOT/binaries/system-$bin/pyrogenesis"
  [ -x "$exe" ] || { echo "no $exe: run deploy.sh $bin" >&2; exit 1; }
  # As the 0ad launcher does, plus pacing.log; config, cache and mods apart from the A25b package's.
  export __GL_THREADED_OPTIMIZATIONS=1
  export XDG_CONFIG_HOME="$BOARD_ROOT/home/config" XDG_CACHE_HOME="$BOARD_ROOT/home/cache" XDG_DATA_HOME="$BOARD_ROOT/home/share"
  export XDG_STATE_HOME="$BOARD_ROOT/home/state"   # 0.28 writes its logs there
  logdir="$XDG_STATE_HOME/0ad/log"
  cmd="$exe -conf=pacing.log:true"
fi
stop() { pkill -KILL -f '^(/usr/games/pyrogenesis|/tmp/pyro|/data/0ad-[^ ]*/pyrogenesis)'; }
stop; sleep 2
xscreensaver-command -deactivate >/dev/null 2>&1
rm -f "/tmp/disp-$tag.txt"
# shellcheck disable=SC2086
setsid stdbuf -oL -eL $cmd -autostart="skirmishes/acropolis_bay_2p" $players -conf=overlay.fps:true \
  -conf=pacing.displaylog:"/tmp/disp-$tag.txt" > "/tmp/0ad-$tag.log" 2>&1 < /dev/null &
i=0; until grep -q "GAME STARTED" "/tmp/0ad-$tag.log" || [ $i -gt 120 ]; do i=$((i+1)); sleep 1; done
sleep "$secs"
rm -f "/tmp/shot-$tag.png"; scrot "/tmp/shot-$tag.png" 2>/dev/null
stop; sleep 1
gmin=$(cat /sys/class/devfreq/57000000.gpu/min_freq); gmax=$(cat /sys/class/devfreq/57000000.gpu/max_freq)
if [ "$gmin" = "$gmax" ]; then echo "clocks: LOCKED by jetson_clocks (GPU floor $gmin)"; else echo "clocks: default (GPU floor $gmin Hz)"; fi
grep -o "Frame pacing[^<]*" "$logdir/mainlog.html"
grep "By update" "/tmp/0ad-$tag.log" | tail -1 | tr ';' '\n' | grep late
python3 /tmp/0ad-bench/dispstats.py "/tmp/disp-$tag.txt"
echo "log /tmp/0ad-$tag.log, display log /tmp/disp-$tag.txt, screenshot /tmp/shot-$tag.png"
