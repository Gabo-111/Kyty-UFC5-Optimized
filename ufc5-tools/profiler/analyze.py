"""Offline analysis of profile-raw.txt (written by kyty_profile.exe).

usage: analyze.py <profile-raw.txt> <kyty_emulator.exe with its .pdb beside it> <llvm-symbolizer.exe>

For the busiest sampled thread it prints:
  - self time by function (emulator) or module (drivers, system DLLs);
  - "attributed" time: each sample charged to the first emulator function on its stack, so time
    inside the GPU driver or the OS counts for the emulator code that called it;
  - driver/system time broken down by that emulator caller;
  - inclusive time by emulator function.
"""
import re
import subprocess
import sys
from collections import Counter, defaultdict

raw_path, exe, symbolizer = sys.argv[1:4]
PREFERRED_BASE = 0x140000000

modules = []  # (name, base, size)
threads = []  # (id, cpu, [stack...])
for line in open(raw_path, encoding="ascii", errors="replace"):
    parts = line.split()
    if not parts:
        continue
    if parts[0] == "module":
        modules.append((parts[1], int(parts[2], 16), int(parts[3], 16)))
    elif parts[0] == "thread":
        threads.append((parts[1], float(parts[2]), []))
    elif parts[0] == "s" and threads:
        threads[-1][2].append([int(a, 16) for a in parts[1:]])

emulator = next(m for m in modules if m[0].lower() == "kyty_emulator.exe")


def module_of(address):
    for name, base, size in modules:
        if base <= address < base + size:
            return name, base
    return None, 0


def in_emulator(address):
    return emulator[1] <= address < emulator[1] + emulator[2]


# Symbolize every emulator address once.
emulator_addresses = sorted({a for _, _, stacks in threads for s in stacks for a in s if in_emulator(a)})
names = {}
if emulator_addresses:
    query = "\n".join(hex(a - emulator[1] + PREFERRED_BASE) for a in emulator_addresses)
    out = subprocess.run([symbolizer, f"--obj={exe}", "--no-inlines"], input=query,
                         capture_output=True, text=True).stdout.replace(chr(13), "")
    blocks = out.strip().split("\n\n")
    for address, block in zip(emulator_addresses, blocks):
        name = block.splitlines()[0] if block else "??"
        for prefix in ("class ", "struct ", "Libs::Graphics::", "Libs::LibKernel::", "Libs::"):
            name = name.replace(prefix, "")
        names[address] = name[:140]


def label(address):
    if in_emulator(address):
        return names.get(address, hex(address))
    module, _ = module_of(address)
    return f"[{module or 'unknown'}]"


def show(title, counter, total, top):
    print(f"\n  {title}:")
    for name, count in counter.most_common(top):
        print(f"    {100.0 * count / total:6.2f}%  {name}")


for thread_id, cpu, stacks in threads[:2]:
    total = max(len(stacks), 1)
    print(f"==== thread {thread_id}: {cpu:.1f}% CPU, {len(stacks)} samples ====")
    self_time = Counter(label(s[0]) for s in stacks)
    attributed = Counter()
    outside = defaultdict(Counter)
    inclusive = Counter()
    for stack in stacks:
        first = next((a for a in stack if in_emulator(a)), None)
        caller = label(first) if first is not None else "[no emulator frame]"
        attributed[caller] += 1
        if not in_emulator(stack[0]):
            outside[label(stack[0])][caller] += 1
        inclusive.update({label(a) for a in stack if in_emulator(a)})
    show("Self time", self_time, total, 40)
    show("Attributed to the first emulator function on the stack", attributed, total, 50)
    for module, callers in sorted(outside.items(), key=lambda kv: -sum(kv[1].values()))[:4]:
        show(f"Time in {module}, by emulator caller", callers, total, 12)
    show("Inclusive (emulator functions)", inclusive, total, 60)
    print()
