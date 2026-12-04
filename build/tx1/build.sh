#!/usr/bin/env bash
# build.sh [--reconfigure]: build pyrogenesis 0.28 for the Jetson TX1's L4T R32.7.6 (Ubuntu 18.04 arm64) in Docker.
# The tree is copied into the Docker volume $VOLUME and built there: SpiderMonkey's build writes both string.h and
# String.h, which a case-insensitive macOS folder can't hold. After the first build only files changed since the
# last copy are sent (deleted files aren't), and make rebuilds only what they touch.
# The build is relocatable (no --bindir/--libdir/--datadir): pyrogenesis finds its libraries next to itself and the
# game's data in ../data. Output: out/0.28/system/ (pyrogenesis, libmozjs128, and GCC 11's libstdc++ and libgcc_s,
# which the board's 18.04 doesn't have), stripped.
# Without UPnP (miniupnpc): Ubuntu 18.04's 1.9 is too old for 0.28, and it only opens a router's port for hosting a
# multiplayer game.
# The first build fetches SpiderMonkey, premake, fcollada and cxxtest (libraries/build-source-libs.sh).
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
# SHELL: SpiderMonkey's configure stops with "Could not detect environment shell!" without it.
docker run --rm --platform linux/arm64 -v "$VOLUME:/build" -v "$OUT:/out" -e RECONFIGURE="$reconfigure" -e SHELL=/bin/sh \
  "$(image_tag)" sh -ec '
  cd /build/0ad/libraries
  # SpiderMonkey without the wasm int8 matrix builtins (moz-intgemm): their aarch64 i8mm code does not build with
  # GCC 11, and the game runs no wasm.
  CONF_OPTS="--disable-wasm-moz-intgemm" ./build-source-libs.sh -j"$(nproc)" --without-nvtt > /build/libs.log 2>&1 \
    || { grep -E "error[: ]" /build/libs.log | grep -v "Werror\|error=" | head -n 20; tail -n 20 /build/libs.log; exit 1; }
  cd ../build/workspaces
  if [ ! -f gcc/Makefile ] || [ "$RECONFIGURE" = 1 ] || [ ../premake/premake5.lua -nt gcc/Makefile ]; then
    ./update-workspaces.sh --without-atlas --without-nvtt --without-tests --without-miniupnpc --with-lto > /build/premake.log 2>&1 \
      || { tail -n 40 /build/premake.log; exit 1; }
  fi
  # gcc-ar: the static libraries hold link-time-optimization objects.
  make -C gcc config=release -j"$(nproc)" AR=gcc-ar pyrogenesis > /build/make.log 2>&1 || { grep -m 20 -B2 -A6 "error" /build/make.log; tail -n 20 /build/make.log; exit 1; }
  rm -rf /out/system && mkdir -p /out/system
  cd ../../binaries/system
  strip -o /out/system/pyrogenesis pyrogenesis
  for lib in lib*.so*; do case "$lib" in *-debug.so) continue;; esac; strip --strip-unneeded -o "/out/system/$lib" "$lib"; done
  cp -L "$(g++ -print-file-name=libstdc++.so.6)" "$(g++ -print-file-name=libgcc_s.so.1)" /out/system/
  # What it needs of glibc: the board has 2.27, as this image does.
  objdump -T /out/system/* 2>/dev/null | grep -o "GLIBC_[0-9.]*" | sort -uV | tail -n 1
'
ls -l "$OUT/system"
