# Ubuntu 18.04 arm64, the userland of NVIDIA's L4T R32.7.6 on the Jetson TX1, for building this fork so it links
# against the board's own libraries (see README.md). Build it on an arm64 host, or anywhere with emulation:
#   docker build --platform linux/arm64 -t 0ad-tx1-build build/tx1
FROM ubuntu:18.04

ARG DEBIAN_FRONTEND=noninteractive
# 0 A.D. A25's build dependencies as Ubuntu 18.04 has them (ICU 60 builds and runs fine), cargo and rustc from
# bionic-updates for SpiderMonkey 78, and debhelper 13 from bionic-backports for building Debian packages.
RUN apt-get update && apt-get install -y --no-install-recommends \
      build-essential fakeroot dpkg-dev dh-exec patch ca-certificates curl xz-utils \
      autoconf automake libtool m4 cmake pkg-config python3 python3-distutils cargo rustc llvm tzdata \
      libboost-dev libboost-filesystem-dev libcurl4-gnutls-dev libenet-dev libfmt-dev libgloox-dev \
      libicu-dev libminiupnpc-dev libogg-dev libopenal-dev libpng-dev libsdl2-dev libsodium-dev \
      libvorbis-dev libwxgtk3.0-gtk3-dev libxcursor-dev libxml2-dev zlib1g-dev libgl1-mesa-dev \
 && apt-get install -y --no-install-recommends -t bionic-backports debhelper \
 && rm -rf /var/lib/apt/lists/*
