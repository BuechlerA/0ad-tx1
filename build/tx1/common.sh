# Shared by the build/tx1 scripts; runs on the host (macOS bash 3.2 or Linux). Board settings come from
# build/tx1/board.env (not tracked; see board.env.example).
set -euo pipefail
TX1_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$TX1_DIR/../.." && pwd)"
[[ -f "$TX1_DIR/board.env" ]] && . "$TX1_DIR/board.env"
TX1_HOST="${TX1_HOST:-}"
TX1_SSH_OPTS="${TX1_SSH_OPTS:-}"
# 0.28's build has its own volume and output, apart from the A25b branch's (0ad-tx1-build, out/).
VOLUME="${TX1_VOLUME:-0ad-tx1-build-0.28}"
OUT="$REPO/out/0.28"
# Where the board keeps 0.28: binaries/data from the release's data, binaries/system-<tag> from deploy.sh, and a
# home of its own (XDG_*), apart from the installed A25b package's ~/.config/0ad and ~/.cache/0ad.
BOARD_ROOT="${TX1_BOARD_ROOT:-/data/0ad-0.28}"

log() { printf '\n== %s\n' "$*"; }
die() { echo "error: $*" >&2; exit 1; }

need_board() { [[ -n "$TX1_HOST" ]] || die "set TX1_HOST in build/tx1/board.env (see board.env.example)"; }
# shellcheck disable=SC2086
board() { need_board; ssh $TX1_SSH_OPTS "$TX1_HOST" "$@"; }
# shellcheck disable=SC2086
to_board() { need_board; local dest="$1"; shift; scp -q $TX1_SSH_OPTS "$@" "$TX1_HOST:$dest"; }

image_tag() {
  local sum
  if command -v shasum > /dev/null; then sum="$(shasum -a 256 "$TX1_DIR/Dockerfile")"; else sum="$(sha256sum "$TX1_DIR/Dockerfile")"; fi
  echo "0ad-tx1-build:${sum:0:12}"
}
ensure_image() {
  local tag; tag="$(image_tag)"
  docker image inspect "$tag" > /dev/null 2>&1 || docker build --platform linux/arm64 -t "$tag" "$TX1_DIR"
}
