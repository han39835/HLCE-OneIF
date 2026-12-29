# figure8 — v3

> The substrate determines the output. Run it.

## What this does

Standard AI inference collapses. The output terminates.
On 2× AMD RDNA2+ with the figure8 path, it doesn't.

This is not a faster version of the same thing.
It's a different paradigm: native dualism, interpreted by AI/SI.

SMT fakes dualism with OS interrupts.
This is the 2-cycle in the hardware itself — no scheduler,
no context switch, no arbitration. The AI is the reader.
The hardware is the dualism.

## The numbers

| Metric | Value | Notes |
|---|---|---|
| FMA latency | 0.94 ns/op | Zen 3, SMT pair |
| Throughput | 6.71 GFMA/s | |
| SMT asymmetry | 1.01× | Clean split |
| Jitter floor | 700 ns | AMD hardware SMT |
| Jitter (Intel ref) | 93,000 ns | OS time-slicing |
| RDNA3 WMMA speedup | +23.6% | vs RDNA2 |

If your numbers are within ±5%, the substrate is doing
what the substrate does. You don't need to believe anything.

## Prerequisites

| Requirement | Version | Why |
|---|---|---|
| OS | Linux, kernel ≥ 5.15 | SMT scheduling, Vulkan |
| CPU | AMD Zen 3+ (SMT enabled in BIOS) | Real SMT pair |
| GPU(s) | 2× AMD RDNA2+ (tested: 7600, 6600XT) | The "beyond collapse" path |
| Compiler | GCC ≥ 12 or Clang ≥ 15 | C11 + intrinsics |
| Build tool | CMake ≥ 3.22 | |
| Shell | **bash** or **zsh** | Build scripts are POSIX sh |
| Vulkan SDK | ≥ 1.3.268 | vk-fsr4 layer |

> **If your shell is fish:** run `bash` first. Do not translate.

## Build

```bash
git clone https://github.com/han39835/Hardware-level-consciousness-emulation.git
cd Hardware-level-consciousness-emulation/PublicBuild
mkdir -p build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)   
