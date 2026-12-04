#!/usr/bin/env bash
# build.sh [--reconfigure]: build pyrogenesis for the Jetson TX1's L4T R32.7.6 (Ubuntu 18.04 arm64) in Docker.
# The tree is copied into the Docker volume $VOLUME and built there: SpiderMonkey's build writes both string.h and
# String.h, which a case-insensitive macOS folder can't hold. After the first build only files changed since the
# last copy are sent (deleted files aren't), and make rebuilds only what they touch.
# It's configured like Ubuntu's package (--bindir=/usr/games, --libdir=/usr/lib/games/0ad,
# --datadir=/usr/share/games/0ad), so the binary runs on a board with the 0ad package installed, using its
# libraries and data. Output: out/pyrogenesis (stripped).
. "$(dirname "$0")/common.sh"
reconfigure=0
[[ "${1:-}" == --reconfigure ]] && reconfigure=1
ensure_image
mkdir -p "$OUT"

stamp="$OUT/.synced"
log "Copying the tree into the $VOLUME volume"
cd "$REPO"
newer=()
[[ -f "$stamp" ]] && newer=(--newer-mtime-than "$stamp")
touch "$stamp.new"
# bsdtar on macOS: no AppleDouble files; GNU tar on Linux takes --newer-mtime in its own spelling.
if tar --version 2>/dev/null | grep -q bsdtar; then
  COPYFILE_DISABLE=1 tar -cf - ${newer[@]+"${newer[@]}"} --exclude .git source build libraries binaries/system
else
  [[ -f "$stamp" ]] && newer=(--newer-mtime "@$(stat -c %Y "$stamp")")
  tar -cf - ${newer[@]+"${newer[@]}"} --exclude .git source build libraries binaries/system
fi | docker run --rm -i --platform linux/arm64 -v "$VOLUME:/build" "$(image_tag)" sh -c 'mkdir -p /build/0ad && tar -xf - -C /build/0ad'
mv "$stamp.new" "$stamp"

log "Building"
# SHELL: SpiderMonkey's configure stops with "Could not detect environment shell!" without it (Ubuntu's packaging
# sets it too).
docker run --rm --platform linux/arm64 -v "$VOLUME:/build" -v "$OUT:/out" -e RECONFIGURE="$reconfigure" -e SHELL=/bin/sh \
  "$(image_tag)" sh -ec '
  cd /build/0ad/build/workspaces
  if [ ! -f gcc/Makefile ] || [ "$RECONFIGURE" = 1 ] || [ ../premake/premake5.lua -nt gcc/Makefile ]; then
    ./update-workspaces.sh --bindir=/usr/games --libdir=/usr/lib/games/0ad --datadir=/usr/share/games/0ad -j"$(nproc)"
  fi
  # gcc-ar: the static libraries hold link-time-optimization objects.
  make -C gcc config=release -j"$(nproc)" AR=gcc-ar pyrogenesis > /build/make.log 2>&1 || { tail -n 40 /build/make.log; exit 1; }
  strip -o /out/pyrogenesis ../../binaries/system/pyrogenesis
'
ls -l "$OUT/pyrogenesis"
