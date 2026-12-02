# KytyPS5-UFC5: work log and results

Goal: make EA SPORTS UFC 5 run as well as possible on KytyPS5 on one mid-range PC, keeping every
change attributable and revertible.

Test PC: Ryzen 5 5600GT (6 cores / 12 threads, 16 MB L3), RTX 3050 6 GB (driver 610.88, the only
Vulkan device), 16 GB DDR4-3600, 1920x1080 monitor at 100 Hz. Game: UFC 5 Europe, `PPSA03541`
(`EP0006-PPSA03541_00-EASPORTSUFC5GAME`), version 01.031.000.

## 1. Starting point

Four folders were compared byte for byte against git:

| Folder | What it was |
|---|---|
| upstream source | [KytyPS5/KytyPS5](https://github.com/KytyPS5/KytyPS5) `61db2f88` (2026-11-26) |
| upstream build | Official `KytyPS5-2026-11-26-61db2f8`, Qt 6.10.3 |
| fork source | [peepoxx/KytyPS5](https://github.com/peepoxx/KytyPS5) `09eaab28` (2026-11-05) |
| fork build | "Source build 09eaab2", Qt 6.8.3, built with IPO |

Findings about the peepoxx fork:

- It is one squashed commit that git places on upstream `a0268f1`, but its tree is really upstream
  `dad900c61` (2026-10-12) plus about 80,000 lines; it was 932 upstream commits behind.
- Its "UFC" profile only triggers on title ID `PPSA23566`, which upstream identifies as **UFC 6**.
  UFC 5 is `PPSA03540` (Americas) / `PPSA03541` (Europe), so none of its UFC switches apply to UFC 5.
- Several of its improvements already exist upstream in another form (global barriers on
  `EVENT_WRITE` removed in `70668fbd`, batched BDA upload barriers in `b510053e`, alpha-to-mask,
  HTile).

The work actually aimed at UFC 5 is [Cozmaaa/KytyPS5](https://github.com/Cozmaaa/KytyPS5), branch
`cozma-ufc5` (`84f029fe`), built on Senaxx's and r2arunku's work. Its README lists one test setup
(an RTX 5070 Ti) and A/B gains measured there.

## 2. Choice of base

Base: upstream `61db2f88`, with changes ported on top as separate commits (branch
`ufc5-integration`). Merging upstream into `cozma-ufc5` gave 231 conflicting files; peepoxx was
further behind still. Each candidate change was checked against upstream:

| Change (origin, gain claimed for UFC 5) | Upstream `61db2f88` | Decision |
|---|---|---|
| Deduplicate full barriers on `EVENT_WRITE` (Cozma, +8 %) | Superseded by `70668fbd` | Not ported |
| Drop FP32 denormal flushes around MAD (r2arunku, +6 %) | Mostly superseded by `77d77221`; the RTX 3050 lacks `shaderDenormFlushToZeroFloat32` anyway | Not ported |
| Collect buffers idle for 60 frames (r2arunku `741ad572`, +19 %) | Missing | Ported (`6f017734`) |
| Flip latch (Cozma `84f029fe`) | Missing | Ported (`f395510f`), on for UFC 5 (`7646922e`) |
| Own cores for the GPU and recording threads (Cozma, +3.6 % / +3.8 %) | Upstream `a21fd80c` reserves a performance core | Not ported: Cozma's code needs 8+ cores, the 5600GT has 6 |
| Batched BDA upload barriers (peepoxx) | Superseded by `b510053e` | Not ported |
| Page fault-ahead, draw-prep scanner, FindImage memo (Cozma, r2arunku) | Missing; tied to October internals that upstream rewrote | Fault-ahead re-implemented independently (`229ac007`); the others not ported |
| ThinLTO / PGO | Not enabled upstream | ThinLTO used for the release build |

## 3. Changes

All on branch `ufc5-integration`; each can be reverted with `git revert`.

1. **`6f017734` Idle buffer collection** (ported from r2arunku `741ad572`). Clean buffers unused for
   `KYTY_BUFFER_IDLE_FRAMES` frames (default 60, 0 = off) are collected through the existing
   non-aggressive path. Buffers holding GPU-written data are never touched. Always on.
2. **`f395510f` Flip latch** (ported from Cozma `84f029fe`). `KYTY_FLIP_LATCH_STEPS=N` splits each
   vblank period into N steps; a late flip is shown at the next step, at most one per period.
3. **`7646922e` UFC 5 title defaults**: `KYTY_FLIP_LATCH_STEPS=2` for `PPSA03540`/`PPSA03541`
   unless the environment sets it.
4. **`229ac007` Write-fault lookahead**. Each CPU write into a watched 4 KiB page costs an exception
   and a protection change, so filling 1 MiB costs 256 of them. When a thread's write faults ascend,
   the next `KYTY_FAULT_AHEAD_PAGES` buffer pages (default 15, 0 = off) are unwatched with it; they
   are re-uploaded on their next GPU use. GPU-modified regions stay watched; textures and the image
   heap keep per-page faults. Always on.
5. **`d88d3840` BDA sync without locks when nothing is queued**. `PrepareBda` ran before every
   BDA-using draw and took two locks and swapped in a fresh `RangeSet` (a heap allocation on MSVC)
   even with an empty queue; an atomic flag now skips all of it.
6. **`7cc29f95` `KYTY_OUTPUT_1080P`**. UFC 5's `param.json` does not enable output resolution
   detection (`attribute3` = 0x5c0000), so it was always told 4K and registered 3840x2160 flip
   buffers. The switch reports 1080p instead. Confirmed working in game.
7. **`23cf1633` `KYTY_TEXTURE_LOD_BIAS` and `KYTY_MAX_ANISOTROPY`**. Lower surface texture detail
   and anisotropy to save memory bandwidth; only anisotropic samplers are affected, so
   post-processing (explicit mips) and shadow compares are untouched.
8. **`f8515c95` Overlay: GPU thread waits shown apart** from present pacing and interrupt delivery.
9. **`5440b82c` Asynchronous pipelines** (`KYTY_ASYNC_PIPELINES`). New graphics pipelines are
   created on a worker thread; jobs copy their shader modules because a program's module vector can
   grow and move them.
10. **`eddc3a6f` Overlay: GPU thread waits split** into CPU readbacks, occlusion queries and other.
11. **`fd3cb905` Async pipelines skip only indexed geometry**. Skipping every draw left a full-screen
    pass (most likely exposure) corrupt once, turning the screen white; now only indexed or indirect
    geometry draws are skipped while their pipeline is created, everything else waits.
12. **`99b97764` Batched readbacks** (`KYTY_READBACK_BATCH`). A forced readback also downloads up to
    eight recently read windows the GPU has rewritten, under the same wait.
13. **`1628fe18` Coalesced submits** (`KYTY_SUBMIT_COALESCE`). The flush at the end of each guest
    command list (about 170 a frame in UFC 5) is deferred unless a priority operation (interrupt,
    flip) waits on the current tick or the last submit is 2 ms old; deferred work is submitted
    before the GPU thread sleeps.
14. **`8ff56faf` `kyty_optimized` launcher**. The launcher is built as `kyty_optimized.exe` and sets
    the switches of changes 6, 7, 9, 12 and 13 unless the environment sets them.
15. **`570101ce` `KYTY_DRAW_STATS`**. Per-frame draw counts grouped by render target, appended to
    `draw_stats.txt` every 5 s.
16. **`7005e8ee` `KYTY_SHADOW_INTERVAL`**. Draws to the shadow atlas (depth only, 4096x4096 or
    larger, no color targets, depth writes on) are rendered on one frame in N, or never with 0. They
    are dropped before their shaders and resources are looked up.

## 4. Measurements

All in-game numbers come from the user's own play sessions on the test PC (performance overlay
readings, a sampling profiler and the draw counter), in the same fight.

| Stage | Result |
|---|---|
| First boot of an early build (3 changes) | Main menu in about 2.5 min; ~9 fps in the menu while 399 pipelines compiled (avg 183 ms, peak 11 s) |
| 1080p output on | Game runs, over 20 fps at best, uneven |
| `23cf1633`, before async pipelines | 23.0 fps (43.4 ms), 7 pipelines created mid-fight (avg 296 ms, peak 1245 ms) causing freezes, VRAM 4.68 / 5.11 GB, system RAM 13.4 / 15.9 GB |
| `5440b82c`, async pipelines | 24.4 fps, worst frame 50 ms; pipeline creation avg 7 ms off the GPU thread; freezes gone |
| `eddc3a6f`, occlusion queries off | 22.4 fps (vs 24.4 with them on): keep occlusion queries on |
| `99b97764`, LTO build, detailed overlay | 24.8 fps, 1 % low 17.2 fps; GPU thread busy 38.3 of 40.3 ms per frame; readback waits 124 -> 117 ms/s (batching barely helped) |
| ThinLTO vs normal build | 24.8 vs 24.4 fps in different captures: no measurable difference |
| `7005e8ee`, shadows every other frame | Shadows flicker (the game clears the atlas every frame); ~24 fps, peaks of 26-27 |
| `7005e8ee`, no shadows | Looks normal without shadows; **25-28 fps, peaks of 30**; GPU ~40 %, CPU ~40 % average |

### Profiler (GPU command thread, 20 s of a fight, full call stacks)

- ~19 % waiting for the GPU: translating compute dispatches reads resource tables (SRTs) that the
  GPU itself has just written. The SRT walker already reads clean bytes from the CPU copy and only
  waits for bytes the GPU really wrote, so this is a real data dependency.
- ~14 % in the NVIDIA driver (`CommitBindings` 3.6 %, dispatches 2.7 %, submits ~2 %).
- 7.5 % running the JIT-compiled SRT walker, 6.8 % in image lookups (`FindImage`), 4.9 % creating
  buffers, 3.7 % in BDA sync.
- A/B with `KYTY_FAULT_AHEAD_PAGES=0` and `KYTY_BUFFER_IDLE_FRAMES=0`: buffer creation 5.0 %, BDA
  sync 4.6 %, 22-24 fps against 24-25. No evidence these two changes hurt; they stay on.

### Draw counter (about 30 s of a fight at ~22 fps)

About 2450 draws and 400 dispatches per frame. About **1200 (46-50 %) go to an 8192x8192
depth-only shadow atlas**, about 850 (33 %) to the main scene (5 color targets at 1068x600, the
internal resolution: the game's dynamic resolution is already at its minimum), the rest to
transparencies, UI and post-processing.

### Game speed

Below 30 fps UFC 5 runs in slow motion in proportion (about 80 % at 24 fps): it advances a fixed
amount of game time per frame. Raising the virtual vblank frequency to 75 raised the 30 fps cap
(the game presents at most every second vblank) but did not fix the slow motion, and above 30 fps
it can make the game run faster than normal. Only more frames per second fix it.

## 5. What was ruled out

- **Editing the game's settings**: `initfs_Ps5` and `Scripts/BootIni/MemoryInit.ini` are encrypted
  by Frostbite (header `00 D1 CE 01`).
- **Lower quality only outside the octagon**: would need per-draw identification of crowd and
  arena from frame captures, and UFC 5 draws much of it indirectly.
- **Driving the game's dynamic resolution**: the GPU timestamps the game sees are written when
  commands are translated, not when the GPU finishes; altering them risks the game clock.
- **Removing compute dispatch barriers, a lock-free texture fault path, memoizing `FindImage`**:
  each could corrupt rendering, for a few percent at most, and could not be validated without long
  test rounds.
- **A faster game clock**: does not help, see Game speed above.

## 6. Recommended settings

- Start with `kyty_optimized.exe`. For no shadows, run `set KYTY_SHADOW_INTERVAL=0` in a command
  prompt and start `kyty_optimized.exe` from it.
- Launcher on: Cache shaders, Relaxed shader float math, Enable occlusion queries.
- Launcher off: Intel CPU compatibility (on AMD), Windows SysV red zone crash protection, Enable
  readback, tiled/storage readback, tessellation (UFC 5 compiled no tessellation shaders), HDR
  (unless the monitor has it), native ray tracing, PS5 Pro mode, PS5 TSC rate.
- Vblank frequency 60. Windows at 60 Hz, or G-SYNC/FreeSync on a monitor that is not 60 Hz: at a
  fixed 100 Hz, frames alternate between 10 and 20 ms on screen.
- Screen resolution 1920x1080: the window size only affects the final scaling.
- Hardware: the limit is one emulator thread, so a faster CPU core helps most; a large-cache AM4 CPU
  (Ryzen 7 5700X3D / 5800X3D) fits the same board. 32 GB of RAM avoids paging during fights.

## 7. Tools

- `ufc5-tools/present-logger`: Vulkan layer timestamping every `vkQueuePresentKHR`, enabled per process
  through `VK_ADD_LAYER_PATH` / `VK_INSTANCE_LAYERS`; `analyze.py` gives FPS, median, p95/p99 and
  1 % lows.
- `ufc5-tools/profiler`: `kyty_profile.exe` samples the busiest emulator threads (about 250 stacks/s
  for 20 s) and writes a summary and a raw dump; `analyze.py` symbolizes the dump with
  `llvm-symbolizer` against the matching `kyty_emulator.exe`/`.pdb` and charges driver/OS time to
  the emulator function that called it.

## 8. Sources

- Upstream: https://github.com/KytyPS5/KytyPS5 (`61db2f88`; `70668fbd`, `77d77221`, `b510053e`,
  `a21fd80c`, `0791f921`)
- peepoxx fork: https://github.com/peepoxx/KytyPS5 (`09eaab28`)
- Cozma fork: https://github.com/Cozmaaa/KytyPS5, branch `cozma-ufc5` (`84f029fe`, `741ad572`)
- UFC 5 title IDs: PlayStation Store pages for `UP0006-PPSA03540_00-BASENAPS5UFC5000` and
  `EP0006-PPSA03541_00-BASEEUPS5UFC5000`
