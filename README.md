# KytyPS5-UFC5 v1.0 (modded build)

**I am not the creator of KytyPS5.** This is a modded build of the KytyPS5 project, tuned for
**EA SPORTS UFC 5**. All credit for the emulator goes to its authors.

- Original project: https://github.com/KytyPS5/KytyPS5
- Please do not report issues with this build on the official KytyPS5 repository: they do not
  maintain it.

KytyPS5-UFC5 starts from upstream KytyPS5 commit `61db2f88` (2026-11-26) and adds performance
changes for mid-range PCs, a launcher with those changes built in, and diagnostic tools.
Everything else is KytyPS5's code. Two of the changes are ported from other community work (see
Credits). The original KytyPS5 README is kept in [README-KytyPS5.md](README-KytyPS5.md).

> No game files are included. You need your own legally obtained PS5 games and system files.

## Download and install

1. Install the [Microsoft Visual C++ Redistributable 2015-2022 (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe)
   if you do not have a recent version.
2. Download `KytyPS5-UFC5-7005e8ee-win64.zip` from the [Releases page](https://github.com/Gabo-111/Kyty-UFC5-Optimized/releases).
3. Extract it to a folder of your choice. There is no installer.
4. Run **`kyty_optimized.exe`**.
5. On first launch, open **Global settings** and add the folder that holds your game under
   **Game folders**, then start the game from the list.

You do not need the official KytyPS5 build.

**Updating:** extract the new zip over the old folder. Your saves and caches (the `_` folders) are
kept. Launcher settings are stored in `C:\ProgramData\Kyty\Kyty.ini`.

## What this build adds

### Engine performance

- **1080p video output** (`KYTY_OUTPUT_1080P`, on). UFC 5 does not allow resolution detection,
  so upstream always reports a 4K display. This build reports 1080p, so the game sets up 1080p
  output buffers.
- **Background pipeline creation** (`KYTY_ASYNC_PIPELINES`, on). New graphics pipelines are
  created on a worker thread instead of stalling the GPU thread, which avoids long freezes the
  first time an effect appears. Meanwhile an indexed geometry draw may be skipped. Full-screen
  passes and draws that write buffers always wait.
- **Coalesced GPU submits** (`KYTY_SUBMIT_COALESCE`, on). The submits that end each guest command
  list are batched. Work is still handed over at once when an interrupt or a flip needs it, and
  never held for more than 2 ms.
- **Batched GPU readbacks** (`KYTY_READBACK_BATCH`, on). Data the game reads often is downloaded
  together under one wait.
- **Lighter surface textures** (`KYTY_TEXTURE_LOD_BIAS=1`, `KYTY_MAX_ANISOTROPY=2`, on). Only
  anisotropic samplers are affected: post-processing and shadows are untouched.
- **Write-fault lookahead** (always on). When a buffer is filled front to back, the next pages are
  unprotected along with the one that faulted.
- **Idle buffer collection** (always on, ported from r2arunku). Buffers unused for 60 frames are
  freed.
- **Lock-free BDA sync** (always on) when nothing is queued.
- **Flip latch for UFC 5** (always on for `PPSA03540`/`PPSA03541`, ported from Cozma). A frame
  that just misses a vblank is shown half a period later instead of a whole one.
- **No-shadows mode** (`KYTY_SHADOW_INTERVAL=0`, off). Skips the shadow map, which takes a large
  share of the draws in UFC 5. The game renders normally, without shadows.

### Fixes in this build's own features

- Background pipeline creation no longer skips full-screen passes. Skipping one could leave a
  corrupt result that later frames reuse, such as a white screen.

### Launcher

- `kyty_optimized.exe` is the standard KytyPS5 launcher, built with the switches marked "on" above
  as defaults. A value set in the environment always wins.

### Diagnostics

- The performance overlay (F2) shows the waits that stall the GPU command thread, split into
  readbacks, occlusion queries and other.
- `KYTY_DRAW_STATS=1` writes per-frame draw counts by render target to `draw_stats.txt`.
- [`ufc5-tools/`](ufc5-tools) holds a sampling profiler for `kyty_emulator.exe` and a Vulkan
  frame-time logger, used to measure this build.

### Build

- ThinLTO, tuned for AMD Zen 3 (instruction set x86-64-v3 / AVX2).
- Local folder paths stripped from the binaries.

## Switches (environment variables)

| Variable | Default | Effect |
|---|---|---|
| `KYTY_OUTPUT_1080P` | 1 | Report a 1080p display instead of 4K |
| `KYTY_ASYNC_PIPELINES` | 1 | Create new pipelines in the background |
| `KYTY_SUBMIT_COALESCE` | 1 | Fewer, larger GPU submits |
| `KYTY_READBACK_BATCH` | 1 | Batch GPU readbacks under one wait |
| `KYTY_TEXTURE_LOD_BIAS` | 1 | Extra mip levels for surface textures (0-4) |
| `KYTY_MAX_ANISOTROPY` | 2 | Anisotropic filtering cap (1-16) |
| `KYTY_SHADOW_INTERVAL` | 1 | Draw the shadow map on 1 frame in N; 0 = no shadows. 2 flickers |
| `KYTY_FAULT_AHEAD_PAGES` | 15 | Pages unprotected ahead of a write fault; 0 = off |
| `KYTY_BUFFER_IDLE_FRAMES` | 60 | Frames before an idle buffer is freed; 0 = off |
| `KYTY_FLIP_LATCH_STEPS` | 2 for UFC 5 | Steps per vblank for late flips; 1 = off |
| `KYTY_DRAW_STATS` | 0 | Write draw statistics to `draw_stats.txt` |

To play without shadows, close the launcher and run in a command prompt from the build folder:

```
set KYTY_SHADOW_INTERVAL=0
kyty_optimized.exe
```

## Requirements

- Windows 10 or 11, 64-bit.
- Microsoft Visual C++ Redistributable 2015-2022 (x64).
- A CPU with AVX2 (x86-64-v3). CPUs without it cannot run this build.
- A Vulkan-capable graphics card.
- Your own legally obtained PS5 games and system files.

## Known limitations

- **Limited testing:** tested only on one PC (Ryzen 5 5600GT, RTX 3050 6 GB, 16 GB RAM), with the
  European version of UFC 5. Other games were not tested.
- **Not all changes measured on their own:** several were found by reading the code.
- **Slow motion at low frame rates:** below 30 FPS, UFC 5 runs slower than real time, because it
  advances a fixed amount of game time per frame.
- **CPU-bound:** performance is limited mainly by a single emulator thread, so CPU single-core
  speed matters more than the graphics card.
- **Missing objects:** with background pipeline creation, an object can be missing for a moment
  the first time it appears.
- **Slow first launch:** the pipeline cache is rebuilt for every new emulator build, so the first
  launch of each game is slower. Keep *Cache shaders* on.
- **Windows only:** only Windows has been built and tested.

## Repository layout

| Ref | Contents |
|---|---|
| Tag [`ufc5`](https://github.com/Gabo-111/Kyty-UFC5-Optimized/tree/ufc5) and branch [`ufc5-integration`](https://github.com/Gabo-111/Kyty-UFC5-Optimized/tree/ufc5-integration) | Exactly the code the v1.0 release was built from: upstream `61db2f88` plus 16 commits |
| Branch `main` | The same changes merged with four newer upstream commits, plus this README, [RESULTS.md](RESULTS.md) (full work log and measurements) and [`ufc5-tools/`](ufc5-tools). This combination has not been built or tested. |

## Building

Build from the `ufc5` tag to get the released code. Clone recursively, because the third-party
libraries are Git submodules:

```
git clone --recursive --branch ufc5 https://github.com/Gabo-111/Kyty-UFC5-Optimized.git
```

Toolchain:

- Visual Studio Build Tools 2022 (MSVC and the Windows SDK)
- LLVM (`clang-cl`)
- CMake and Ninja
- Qt 6.10.3 (`msvc2022_64`)
- glslang

Then, from an x64 developer prompt in the cloned folder, the commands used for this release:

```
cmake -S . -B _Build/lto -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl ^
  -DCMAKE_PREFIX_PATH=C:/Qt/6.10.3/msvc2022_64 ^
  "-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON" ^
  "-DCMAKE_CXX_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /clang:-mtune=znver3" ^
  "-DCMAKE_C_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /clang:-mtune=znver3"
cmake --build _Build/lto --target launcher
cmake --install _Build/lto --prefix _Build/lto/install
```

`_Build/lto/install` then contains `kyty_optimized.exe`, `kyty_emulator.exe` and the Qt DLLs.

## Credits

- [KytyPS5](https://github.com/KytyPS5/KytyPS5) and its authors: the emulator.
- r2arunku (`741ad572`): idle buffer collection.
- Cozma ([Cozmaaa/KytyPS5](https://github.com/Cozmaaa/KytyPS5), `84f029fe`): flip latch.

## License

KytyPS5 is distributed under the GNU GPL v2 (see `LICENSE` and the `LICENSES` folder). This
modded build keeps the same license. Its complete source code is published in this repository
(tag `ufc5`), and every change is a separate commit with its reasoning in the commit message.
