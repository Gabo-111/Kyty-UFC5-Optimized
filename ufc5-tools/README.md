# KytyPS5-UFC5 measurement tools

Two small standalone tools used to measure this build. They are not part of the emulator build.

## present-logger

A Vulkan explicit layer that records the host time of every `vkQueuePresentKHR` call to a CSV,
without changing what the application sees, so it measures any KytyPS5 build the same way.

Build (x64 developer prompt, with `clang-cl` or `cl`):

```
clang-cl /O2 /std:c++20 /EHsc /MT /LD /I <KytyPS5>/3rdparty/Vulkan-Headers/include ^
  present_logger.cpp /Fe:VkLayer_present_logger.dll
```

Use it for one process only:

```
set VK_ADD_LAYER_PATH=<folder with VkLayer_present_logger.json and the .dll>
set VK_INSTANCE_LAYERS=VK_LAYER_KYTY_present_logger
set KYTY_PRESENT_LOG=<output .csv>
kyty_emulator.exe --game <game folder>
```

`analyze.py <presents.csv> [start_s] [end_s]` prints FPS, median, p95/p99 frame time, 1 % lows
and frames over 25/50 ms.

## profiler

`kyty_profile.cpp` is a sampling profiler for a running `kyty_emulator.exe`. It picks the three
busiest threads, samples their call stacks for 20 s and writes `profile.txt` (summary) and
`profile-raw.txt` (every stack with the module list) next to itself.

Build:

```
clang-cl /O2 /std:c++20 /EHsc /MT kyty_profile.cpp /Fe:kyty_profile.exe
```

Run it while the game is in the scene to measure. Then symbolize the raw dump with the
`kyty_emulator.exe` and `kyty_emulator.pdb` of the same build:

```
python analyze.py profile-raw.txt <kyty_emulator.exe> <llvm-symbolizer.exe>
```

It prints self time, time charged to the first emulator function on each stack (so GPU driver and
OS time counts for the emulator code that called it), driver time by caller, and inclusive time.
