#!/usr/bin/env bash
# deploy.sh <tag>: copy out/pyrogenesis to the board as /tmp/pyro-<tag>, with the board-side bench scripts in
# /tmp/0ad-bench/. It uses the installed 0ad package's libraries and data.
. "$(dirname "$0")/common.sh"
[[ $# -eq 1 ]] || die "usage: deploy.sh <tag>"
[[ -f "$OUT/pyrogenesis" ]] || die "no out/pyrogenesis: run build/tx1/build.sh first"
board 'mkdir -p /tmp/0ad-bench'
to_board /tmp/0ad-bench/ "$TX1_DIR"/bench/*
to_board "/tmp/pyro-$1" "$OUT/pyrogenesis"
echo "on the board: /tmp/pyro-$1"
