#!/usr/bin/env bash
# measure.sh <tag|installed> <1ai|2ai> [seconds]: run an Acropolis Bay match on the board's HDMI screen with the
# frame pacer's display log on, and print the display intervals. <tag> is a 0.28 build from deploy.sh;
# "installed" is the A25b 0ad package as installed. Check the clocks first (clocks.sh): results depend on them.
. "$(dirname "$0")/common.sh"
[[ $# -ge 2 ]] || die "usage: measure.sh <tag|installed> <1ai|2ai> [seconds]"
board 'mkdir -p /tmp/0ad-bench'
to_board /tmp/0ad-bench/ "$TX1_DIR"/bench/*
board "BOARD_ROOT='$BOARD_ROOT' sh /tmp/0ad-bench/pace.sh $1 $2 ${3:-150}"
