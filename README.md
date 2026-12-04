# 0 A.D. for the Jetson TX1: an experimental, TX1-optimized fork of 0 A.D. 0.28

**Unofficial and experimental.** This is a fork of [0 A.D.](https://play0ad.com) 0.28.0 ("Boiorix"), Wildfire Games' free real-time strategy game, tuned to play smoothly on an NVIDIA Jetson TX1 developer kit running NVIDIA's L4T R32.7.6 (Ubuntu 18.04 arm64). It is not affiliated with or endorsed by Wildfire Games. This branch, `tx1-0.28`, starts at the `v0.28.0` tag of [gitea.wildfiregames.com/0ad/0ad](https://gitea.wildfiregames.com/0ad/0ad). The `tx1` branch holds the same work on Alpha 25b, from Wildfire Games' former GitHub mirror, with a fuller account of how the frame rate was found.

The TX1 is a 2015 board: four Cortex-A57 cores at 1.73 GHz and a 256-core Maxwell GPU. 0 A.D. does nearly all of a match's work on one of those cores. This fork shows a **perfectly even 30 fps** at 1080p: the 99th-percentile frame time equals the median.

## Results

Measured on a Jetson TX1 dev kit at its default clocks, 1920×1080 at 60 Hz, Acropolis Bay with Petra AIs, on 2026-12-04. These are display intervals, from the engine's own display log (GPU timestamps and the display's refresh counter), with the first 300 frames skipped:

| Match | Length | Frames shown late, 0.28 | Same match, A25b (`tx1`) | p1 / p50 / p99, 0.28 |
|---|---|---|---|---|
| You against one AI | 150 s | 0.25 % | 0.49 % | 33.33 / 33.33 / 33.33 ms |
| Two AIs, observer | 300 s | 0.26 % and 0.31 % (two runs) | 0.77 % | 33.33 / 33.33 / 33.33 ms |

More than 99.6 % of frames are on screen for exactly two refreshes. Runs vary by a few tenths of a point. The frame rate without pacing hasn't been measured on 0.28 (A25b: 63–65 fps with two AIs).

## What's in the `tx1-0.28` branch

On top of the `v0.28.0` tag:

1. **The launcher finds `/usr/games/pyrogenesis`**, from Debian's and Ubuntu's 0ad packaging.
2. **TX1 tuning** (`build/premake/premake5.lua`, `build/resources/0ad.sh`, `build/resources/tx1-local.cfg`): Cortex-A57 code generation, NVIDIA's threaded OpenGL driver switched on by the `0ad` launcher, and lighter default settings with vsync and frame pacing on.
3. **Building with GCC 11**, the newest for Ubuntu 18.04: three small changes where 0.28 relies on GCC 12's library (`ModuleLoader.h`, `FontManager.h`, `TextRenderer.cpp`).
4. **Even frame pacing** (`source/main.cpp`, `source/ps/Game.*`, `source/renderer/Renderer.*`, `source/simulation2/`): described below.
5. **This README and `build/tx1/`:** an Ubuntu 18.04 arm64 build environment, and scripts to build, deploy and measure on a board.

Our changes are marked `tx1-mainline:` in comments.

## How the pacing works

- **The display's refresh counter paces the frames.** NVIDIA's L4T driver ignores a swap interval of 2, and 0 A.D.'s own limiter sleeps after the swap, so neither gives even frames. NVIDIA's GLX has `GLX_SGI_video_sync`: with `vsync = true` and `pacing.refreshes = N`, the engine swaps each frame for the Nth refresh after the previous frame's. The counter is polled with a timeout, not waited on, as it stops while the screen is off. In 0.28 the pacer runs from a callback just before the renderer's `Present`, with the GL backend only.
- **A game turn's work is spread over the frames after it.** Five times a second the game runs a turn on its main thread, too much for one 33 ms frame on the TX1. The fork runs it over the six frames each turn gets at 30 fps:
  1. the turn's start (`TurnStart` and the queued commands);
  2. the rest of the turn (the `Update` messages, movement);
  3. its tail: the AI reads the game's state, and the pathfinder updates its grid;
  4. the GUI's update and the JavaScript garbage collection;
  5. and 6. one AI player's scripts per frame, then the AIs' commands are queued.

  0.28 reads the AI's state and queues its commands at the end of each turn. The fork keeps the read exactly there, so the AI decides from the same state. Only its scripts run later, and its commands are queued before the next turn reads them. Anything still pending runs before the next turn, a save, a state hash or the flush of destroyed entities. So the turns and the AIs' commands should be the same as upstream's: replays and multiplayer shouldn't go out of sync. That is by design and hasn't been tested yet.
- **The units' visibility after a turn is refreshed a third per frame**, round-robin, instead of all at once (11–54 ms in a two-AI match on A25b).
- **With the threaded driver, swap times lie.** `SDL_GL_SwapWindow` returns at once, so `pacing.displaylog` takes a `GL_TIMESTAMP` at the end of each frame's drawing and works out the refresh each frame actually reached. All the numbers above come from it.
- **Check your clocks before measuring.** `jetson_clocks` lasts until a reboot and pins the CPU's and GPU's clock floors at their maximums. All results above are at the defaults; `build/tx1/clocks.sh` checks.
- **The remaining late frames** are mostly a turn's second half that doesn't fit beside drawing a frame. The next step would be the AI on its own thread with its own JavaScript runtime.

## Building

With the scripts in `build/tx1/`, on any host with Docker and arm64 (or emulation):

```bash
cp build/tx1/board.env.example build/tx1/board.env   # your board's SSH address and options
build/tx1/build.sh            # builds in a Docker volume (Ubuntu 18.04 arm64) → out/0.28/system/; incremental after the first
build/tx1/deploy.sh mytest    # → /data/0ad-0.28/binaries/system-mytest on the board
build/tx1/clocks.sh           # are the clocks locked by jetson_clocks?
build/tx1/measure.sh mytest 2ai 150   # a match on the board's screen, then p1/p50/p99 and the late frames
```

- **The build environment** (`build/tx1/Dockerfile`) is Ubuntu 18.04 arm64, so the binary links against the board's own system libraries. Ubuntu 18.04's tools are too old for 0.28, so the image adds GCC 11 (ubuntu-toolchain-r PPA), Python 3.8 and Rust 1.79 with cbindgen for SpiderMonkey 128, fmt 10, and Boost 1.83's headers.
- **The build is relocatable.** `out/0.28/system/` holds `pyrogenesis`, SpiderMonkey and Collada, and GCC 11's `libstdc++` and `libgcc_s`, found next to the binary (rpath `$ORIGIN`). It needs glibc 2.27, so nothing on the board is changed. The game's data is the official release's, `0ad-0.28.0-unix-data.tar.xz` from releases.wildfiregames.com, unpacked so that `binaries/data` sits beside `binaries/system-<tag>`. `deploy.sh` installs `tx1-local.cfg` as the data's `config/local.cfg`. `measure.sh` runs the game with its own `XDG_*` home, apart from any installed 0ad.
- **Left out:** the Atlas editor, NVTT, the tests, and UPnP port forwarding (Ubuntu 18.04's miniupnpc is too old). SpiderMonkey is built without wasm's `moz-intgemm`, whose aarch64 code doesn't build with GCC 11; the game runs no wasm.
- **It builds in a Docker volume, not a macOS folder:** SpiderMonkey writes both `string.h` and `String.h`, which a case-insensitive filesystem can't hold.

Run with `__GL_THREADED_OPTIMIZATIONS=1` set, as `build/resources/0ad.sh` does.

## Settings

`tx1-local.cfg` sets the defaults. The game's options menu saves to `user.cfg` in the game's config folder, which wins over it, so anything can be turned back on.

| Setting | Effect |
|---|---|
| `rendererbackend = "gl"`, `gpuskinning = true` | GLSL, with units animated on the GPU |
| `shadows`, `silhouettes`, `fog`, `particles`, `postproc` off; `materialmgr.quality = 0`, `textures.quality = 1` | Lighter on the GPU |
| `vsync = true`, `[pacing] refreshes = 2` | An even 30 fps at 60 Hz |
| `pacing.refreshes = 0` | Pacing off: faster, shown unevenly |
| `pacing.log = true` | Prints late frames, and statistics by what each frame carried |
| `pacing.displaylog = <file>` | Each frame's display interval in µs, and what it carried |

The lighter settings were measured one by one on A25b and carried over to 0.28 by name. Post-processing, on by default since A26, is off.

## Not tested

- **Multiplayer, replays, saved games and the Vulkan backend** haven't been tried on 0.28 with the pacing and the turn spreading.
- **Hand play:** the matches above were AI matches started from the command line. The game hasn't been played by hand with a mouse and keyboard on the TX1 yet.
- **Other boards:** only the TX1 has been tried. Pacing needs `GLX_SGI_video_sync`, and is off where the driver lacks it.

## License and credits

0 A.D. is © Wildfire Games. Its code is under the GPL 2.0 or later and its art and data under CC BY-SA 3.0 (see `LICENSE.md`); this fork's changes are under the same terms. The launcher fix is by Debian's and Ubuntu's 0ad maintainers, credited in its commit. The TX1 work comes from tx1-mainline, a project bringing current Linux to the Jetson TX1.
