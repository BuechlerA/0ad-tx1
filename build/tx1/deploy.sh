#!/usr/bin/env bash
# deploy.sh <tag>: copy out/0.28/system/ to the board as $BOARD_ROOT/binaries/system-<tag>/ (pyrogenesis finds the
# game's data in ../data, the release's data unpacked into $BOARD_ROOT), install build/resources/tx1-local.cfg as
# the data's config/local.cfg, and put the board-side bench scripts in /tmp/0ad-bench/.
. "$(dirname "$0")/common.sh"
[[ $# -eq 1 ]] || die "usage: deploy.sh <tag>"
[[ -x "$OUT/system/pyrogenesis" ]] || die "no out/0.28/system/pyrogenesis: run build/tx1/build.sh first"
board "test -d '$BOARD_ROOT/binaries/data/mods/public'" || die "no 0.28 data in $BOARD_ROOT/binaries/data on the board"
board "mkdir -p /tmp/0ad-bench '$BOARD_ROOT/binaries/system-$1' '$BOARD_ROOT/home'"
to_board /tmp/0ad-bench/ "$TX1_DIR"/bench/*
to_board "$BOARD_ROOT/binaries/system-$1/" "$OUT"/system/*
to_board "$BOARD_ROOT/binaries/data/config/local.cfg" "$REPO/build/resources/tx1-local.cfg"
echo "on the board: $BOARD_ROOT/binaries/system-$1/pyrogenesis"
