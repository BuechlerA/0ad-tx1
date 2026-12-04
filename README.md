# 0 A.D. for the Jetson TX1: an experimental, TX1-optimized fork of Alpha 25b

**Unofficial and experimental.** This is a fork of [0 A.D.](https://play0ad.com) Alpha 25b ("Yaunā"), Wildfire Games' free real-time strategy game, tuned to play smoothly on an NVIDIA Jetson TX1 developer kit running NVIDIA's L4T R32.7.6. It is not affiliated with or endorsed by Wildfire Games. 0 A.D. itself now lives at [gitea.wildfiregames.com/0ad/0ad](https://gitea.wildfiregames.com/0ad/0ad); this repository forks their former GitHub mirror at the `A25b` tag, on the `tx1` branch.

The TX1 is a 2015 board: four Cortex-A57 cores at 1.73 GHz and a 256-core Maxwell GPU. As released, A25 does nearly all its work on one of those cores, and ran at **27–30 fps** at 1080p. This fork makes it run at **60+ fps** unpaced, or at a **perfectly even 30 fps**, with the 99th-percentile frame time equal to the median.

## Results

Measured on a Jetson TX1 dev kit at its default clocks, 1920×1080 at 60 Hz, Acropolis Bay with Petra AIs, on 2026-12-04. These are display intervals, from the engine's own display log (GPU timestamps and the display's refresh counter), with the first 300 frames skipped:

| Match | Length | Frames shown late | p1 | p50 | p99 |
|---|---|---|---|---|---|
| You against one AI | 150 s | 0.49 % | 33.33 ms | 33.33 ms | 33.33 ms |
| Two AIs, observer | 300 s | 0.77 % | 33.33 ms | 33.33 ms | 33.33 ms |

Over 99 % of frames are on screen for exactly two refreshes. Unpaced, the same build runs at 63–65 fps with two AIs (table below), but its frames carrying a game turn took 35–57 ms: a hitch five times a second. The mouse cursor is the X server's hardware cursor and moves at the screen's full 60 Hz, paced or not.

How the frame rate was reached, one change at a time (two AIs, frame counter 30–45 s into the match):

| Change | fps |
|---|---|
| As released, the game's default settings | 28–30 |
| GLSL renderer with GPU skinning; shadows and silhouettes off | 42–44 |
| NVIDIA's threaded driver (`__GL_THREADED_OPTIMIZATIONS=1`) | 53 |
| Fog and particles off | 54 |
| Built for the Cortex-A57 (`-mcpu=cortex-a57`, `-fstack-protector-strong`, no forced frame pointers) | 54 |
| Material quality 0, texture quality 3 | 54 |
| The game's frame limiter off | 61 |
| Link-time optimization (LTO) | 63–65 |
| `sudo jetson_clocks` (optional: memory clock locked at its maximum) | 66–68 |

## What's in the `tx1` branch

On top of the `A25b` tag:

1. **Build fixes for current toolchains**, from Debian's and Ubuntu's 0ad packaging, with their authors kept: SpiderMonkey on armhf with GCC 11 and with Python 3.10, Atlas with glibc 2.35, building as root (in a container), and the launcher finding `/usr/games/pyrogenesis`.
2. **TX1 tuning** (`build/premake/premake5.lua`, `build/resources/0ad.sh`, `build/resources/tx1-local.cfg`): Cortex-A57 code generation with LTO, NVIDIA's threaded OpenGL driver switched on by the `0ad` launcher, and lighter default settings with vsync and frame pacing on.
3. **Even frame pacing** (`source/main.cpp`, `source/ps/Game.*`, `source/simulation2/`): described below.
4. **This README and `build/tx1/`:** an Ubuntu 18.04 arm64 build environment, and scripts to build, deploy and measure on a board.

## How the pacing works, and what we learned

- **0 A.D.'s own limiter can't pace evenly.** `adaptivefps.session = 30` gave a median of 32 ms but a p99 of 61–63 ms. It sleeps *after* the swap, for what's left of the period since the previous frame began, so a long frame is followed by a short one. Asking the driver for a swap interval of 2 doesn't help either: NVIDIA's L4T driver silently keeps 1.
- **The display's refresh counter does work.** NVIDIA's L4T GLX has `GLX_SGI_video_sync` (no `GLX_OML_sync_control`). With `vsync = true` and `pacing.refreshes = N`, the engine reads the counter and swaps each frame for the Nth refresh after the previous frame's. The counter is polled with a timeout rather than waited on: it stops while the screen is blanked and resets when the TV comes back on, and `glXWaitVideoSyncSGI` blocks while it's off.
- **With the threaded driver, swap times lie.** `SDL_GL_SwapWindow` returns at once, so logging swap-to-swap times showed evenness that wasn't on screen. The display log instead takes a `GL_TIMESTAMP` at the end of each frame's drawing (read four frames later) and works out the refresh each frame actually reached.
- **A turn was too much for one frame.** Five times a second, the game runs a turn on its main thread: the simulation, the GUI's update, the AIs' scripts and the JavaScript garbage collection. This fork spreads that work over the six frames each turn gets at 30 fps:
  1. the turn's start (`TurnStart` and the queued commands, including the AIs' big batches);
  2. the rest of the turn (the `Update` messages, movement);
  3. the GUI's update, with the garbage collection;
  4. the AIs' setup;
  5. and 6. one AI player per frame.

  Nothing else changes the simulation's state in between. Anything still pending runs before the next turn, a save, a state hash or the flush of destroyed entities, so the turns play out and the AIs decide exactly as before.
- **The biggest single cost of a turn's frame was rendering's visibility pass.** After every turn, `UnitRenderer::RenderSubmit` recomputed every unit's visibility: 11–54 ms in a two-AI match. The fork refreshes a third of the units per frame, round-robin. A unit entering or leaving the world is still updated at once.
- **Running the next turn early, to have it ready, made things worse**: 2.55 % of frames late against 1.73 % without (two AIs, both with the clocks locked). It was dropped.
- **Check your clocks before measuring.** `jetson_clocks` lasts until a reboot and quietly changes every result: it pins the CPU's and GPU's clock floors at their maximums (1734 and 998 MHz). At the defaults the CPU floor moves by itself between 102 and 1200 MHz and the GPU's is 76.8 MHz. All results above are at the defaults; `build/tx1/clocks.sh` checks.
- **The remaining <1 % of late frames** are a turn's second half or one AI player's computation that doesn't fit beside drawing a frame in 33 ms. Removing those would need the AI on its own thread with its own JavaScript runtime: a much larger change.

## Building

**The tested route:** Debian packages for L4T R32.7.6 (Ubuntu 18.04 arm64). The measured binaries were built from Ubuntu 22.04's `0ad` 0.0.25b-2 source package, Ubuntu's patches applied and then this branch's tuning and pacing, with `dpkg-buildpackage` in the container described by `build/tx1/Dockerfile` (with `AR=gcc-ar`, because the static libraries hold LTO objects, and `-d` for ICU 60). `build/resources/tx1-local.cfg` is installed as `/usr/share/games/0ad/config/local.cfg`. Every file this branch changes is byte-identical to that tested tree, apart from a comment in `tx1-local.cfg`.

**From this branch directly**, with the scripts in `build/tx1/`, on any host with Docker and arm64 (or emulation):

```bash
cp build/tx1/board.env.example build/tx1/board.env   # your board's SSH address and options
build/tx1/build.sh            # builds in a Docker volume (Ubuntu 18.04 arm64) → out/pyrogenesis; incremental after the first
build/tx1/deploy.sh mytest    # → /tmp/pyro-mytest on the board
build/tx1/clocks.sh           # are the clocks locked by jetson_clocks?
build/tx1/measure.sh mytest 2ai 150   # a match on the board's screen, then p1/p50/p99 and the late frames
```

`build.sh` configures the build like Ubuntu's package (`--bindir=/usr/games --libdir=/usr/lib/games/0ad --datadir=/usr/share/games/0ad`), so the engine runs on a board that has the 0ad package installed, using its libraries and data. Built this way and run on the board on 2026-12-04, two AIs for 150 s: 0.84 % of frames late, p99 33.33 ms, the same as the packaged engine. SpiderMonkey's configure needs `SHELL` set, and the static libraries hold LTO objects, so the build uses `AR=gcc-ar`; `build.sh` does both. It builds in a Docker volume, not a macOS folder: SpiderMonkey writes both `string.h` and `String.h`, which a case-insensitive filesystem can't hold.

For a self-contained tree instead, configure without those paths and copy `build/resources/tx1-local.cfg` to `binaries/data/config/local.cfg`; that way hasn't been tried. Run with `__GL_THREADED_OPTIMIZATIONS=1` set, as `build/resources/0ad.sh` does.

## Settings

`tx1-local.cfg` sets the defaults. The game's options menu saves to `~/.config/0ad/config/user.cfg`, which wins over it, so anything can be turned back on.

| Setting | Effect |
|---|---|
| `vsync = true`, `[pacing] refreshes = 2` | An even 30 fps at 60 Hz |
| `pacing.refreshes = 0` | Pacing off: up to 60+ fps, shown unevenly |
| `pacing.log = true` | Prints late frames, and statistics by what each frame carried |
| `pacing.displaylog = <file>` | Each frame's display interval in µs, and what it carried |

For example, to log a match's display intervals:

```bash
0ad -autostart="skirmishes/acropolis_bay_2p" -autostart-ai=1:petra -autostart-ai=2:petra -autostart-player=-1 \
    -conf=pacing.displaylog:/tmp/display.txt
```

## Not tested

Multiplayer, replays, saved games and the Atlas scenario editor have not been tried with the frame pacing and the turn spreading. These code paths finish any pending turn work before they read the game's state, but nobody has run them yet. The matches above were AI matches started from the command line; the game hasn't been played by hand with a mouse and keyboard on the TX1 yet. Only the TX1 has been tried: other Jetsons, or other ARM boards with NVIDIA's driver, may or may not benefit. Pacing needs `GLX_SGI_video_sync`, and is off where the driver lacks it.

## License and credits

0 A.D. is © Wildfire Games. Its code is under the GPL 2.0 or later and its art and data under CC BY-SA 3.0 (see `LICENSE.txt`); this fork's changes are under the same terms. The build fixes in the first commits are by Debian's and Ubuntu's 0ad maintainers and upstream contributors, credited in each commit. The TX1 work comes from tx1-mainline, a project bringing current Linux to the Jetson TX1.
