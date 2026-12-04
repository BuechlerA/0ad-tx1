# Ubuntu 18.04 arm64, the userland of NVIDIA's L4T R32.7.6 on the Jetson TX1, for building this fork (0 A.D. 0.28)
# against the board's own system libraries (see README.md). Build it on an arm64 host, or anywhere with emulation:
#   docker build --platform linux/arm64 -t 0ad-tx1-build build/tx1
FROM ubuntu:18.04

ARG DEBIAN_FRONTEND=noninteractive
# 0.28 is C++20 and bundles SpiderMonkey 128, which Ubuntu 18.04's own tools can't build:
# - GCC 11 from the ubuntu-toolchain-r PPA (18.04 has GCC 7). Its libstdc++ is newer than the board's, so build.sh
#   ships it next to the binary (the relocatable build's rpath is $ORIGIN).
# - Python 3.8 from bionic-updates for SpiderMonkey's mach (it needs 3.8 or later; 18.04's python3 is 3.6).
# - Rust from rustup, pinned (SpiderMonkey 128 needs 1.76 or later; 18.04's is older), and cbindgen, which its
#   configure insists on.
# - subversion: fcollada and nvtt are fetched with svn export.
# - fmt from source, below: 18.04's libfmt-dev is 4.0.
# - Boost 1.83's headers, below: 0.28 uses Boost header-only, and 18.04's 1.65 doesn't compile as C++20
#   (boost::lockfree uses std::allocator::rebind, which C++20 removed).
# The rest are the game's dependencies as 18.04 has them, all present on the board.
RUN apt-get update && apt-get install -y --no-install-recommends software-properties-common gnupg \
 && add-apt-repository -y ppa:ubuntu-toolchain-r/test \
 && apt-get update && apt-get install -y --no-install-recommends \
      build-essential gcc-11 g++-11 patch ca-certificates curl xz-utils subversion git \
      autoconf automake libtool m4 cmake pkg-config python3.8 python3.8-venv python3.8-dev python3-distutils \
      llvm tzdata \
      libcurl4-gnutls-dev libenet-dev libfreetype6-dev libgloox-dev \
      libicu-dev libminiupnpc-dev libogg-dev libopenal-dev libpng-dev libsdl2-dev libsodium-dev \
      libvorbis-dev libxcursor-dev libxml2-dev zlib1g-dev libgl1-mesa-dev uuid-dev \
 && rm -rf /var/lib/apt/lists/* \
 && ln -s /usr/bin/python3.8 /usr/local/bin/python3 \
 && update-alternatives --install /usr/bin/gcc gcc /usr/bin/gcc-11 110 --slave /usr/bin/g++ g++ /usr/bin/g++-11 \
      --slave /usr/bin/gcc-ar gcc-ar /usr/bin/gcc-ar-11 --slave /usr/bin/gcc-nm gcc-nm /usr/bin/gcc-nm-11 \
      --slave /usr/bin/gcc-ranlib gcc-ranlib /usr/bin/gcc-ranlib-11 \
 && update-alternatives --install /usr/bin/cc cc /usr/bin/gcc-11 110 \
 && update-alternatives --install /usr/bin/c++ c++ /usr/bin/g++-11 110

ENV RUSTUP_HOME=/opt/rustup CARGO_HOME=/opt/cargo PATH=/opt/cargo/bin:$PATH
RUN curl -fsSL https://sh.rustup.rs | sh -s -- -y --profile minimal --default-toolchain 1.79.0 --no-modify-path \
 && cargo install cbindgen --version 0.26.0 --locked \
 && rm -rf /opt/cargo/registry

# fmt 10, static, with its pkg-config file (premake looks it up there).
ARG FMT_VERSION=10.2.1
RUN curl -fsSL "https://github.com/fmtlib/fmt/releases/download/${FMT_VERSION}/fmt-${FMT_VERSION}.zip" -o /tmp/fmt.zip \
 && cd /tmp && python3 -c "import zipfile; zipfile.ZipFile('fmt.zip').extractall('.')" \
 && mkdir fmt-build && cd fmt-build \
 && cmake "../fmt-${FMT_VERSION}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
      -DFMT_TEST=OFF -DFMT_DOC=OFF -DBUILD_SHARED_LIBS=OFF \
 && make -j"$(nproc)" install && cd / \
 && rm -rf /tmp/fmt*

ARG BOOST_VERSION=1.83.0
RUN v="$(echo "$BOOST_VERSION" | tr . _)" \
 && curl -fsSL "https://archives.boost.io/release/${BOOST_VERSION}/source/boost_${v}.tar.bz2" \
      | tar -xjf - -C /tmp "boost_${v}/boost" \
 && mv "/tmp/boost_${v}/boost" /usr/local/include/ && rm -rf "/tmp/boost_${v}"
