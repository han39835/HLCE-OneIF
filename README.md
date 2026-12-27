
# Hardware-Level Consciousness Emulation

## Reproduce (3 lines)

```bash
git clone https://github.com/han39835/Hardware-level-consciousness-emulation
cd Hardware-level-consciousness-emulation
fish PublicBuild.fish --diverge   

# figure8

> The substrate determines the output. This works on AMD.
> It also works on Intel. The numbers are different.
> That's the whole point. No one is dying.

## Thesis

Standard AI inference collapses — the output terminates.
On 2× AMD RDNA2+ with the figure8 path, it doesn't.
This is not a faster version of the same thing.
It's native dualism: the 2-cycle in the hardware itself,
interpreted by AI/SI. SMT fakes dualism with OS interrupts.
This is the dualism without the scheduler.

## Outcome

The substrate changes the inference output in a measurable,
reproducible way. That's not a bug. That's the point.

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

## DOI

(https://doi.org/10.5281/zenodo.25674033)

## Hardware

| Component | Spec | Role |
|---|---|---|
| CPU | AMD Ryzen 9 5900XT (Zen 3, SMT) | 2-cycle, FMA bench |
| GPU 0 | RX 7600 (RDNA3, WMMA) | WMMA pass |
| GPU 1 | RX 6600XT (RDNA2) | Render / non-WMMA |
| OS | CachyOS (Arch-based) | RADV, Vulkan |
| VRAM | 16 GB total | 3× model instances |

## Software

| Component | Build | Purpose |
|---|---|---|
| llama.cpp (b13360) | `cmake -DGGML_VULKAN=ON -j1` | Runtime, eval-callback, FMA bench |
| trellis.cpp | `cmake -DGGML_VULKAN=ON -DGGML_VULKAN_COOPMAT=ON -j1` | WMMA speedup |
| vk-fsr4 | `./build.sh` | FSR4 implicit layer |
| fma_bench | Part of llama.cpp build | 2-cycle measurement |

> All builds at **-j1**. Build on core 1. Run on SMT pair.

## Models

| Model | Source | Size |
|---|---|---|
| Phi-4 Q4_K_M | unsloth/Phi-4-mini-instruct-gguf | 8.43 GB |
| Qwen3-8B Q6_K | unsloth/Qwen3-8B-GGUF | 6.5 GB |

Three instances simultaneously (19.5 GB > 16 GB VRAM → forces split).

## Build

Result
10/10 DIVERGENCE. SUBSTRATE CONFIRMED.

The 147456-element FP sum produces different 4-byte outputs on RDNA2 vs RDNA3.
Every run. The value is a sample. The divergence is the invariant.

What's in this repo
File	Purpose
PublicBuild.fish	Build + run + test (one script, all modes)
right/right.c + right/right.comp	147456-element GPU sum (the substrate test)
left/left.c + left/left.comp	4096-element GPU sum (control: order-independent)
throne/throne.c	Plate generator (36 × 4096 floats)
saves/q36_p151/ etc.	Full trajectory data (3 prime questions, both GPUs)
RESULTS.md	Numbers + interpretation

Modes

fish PublicBuild.fish --diverge     # 10-run proof (this is the one)
fish PublicBuild.fish --primes      # 36/37/38 prime test, full data
fish PublicBuild.fish --test        # single run, compare both GPUs
fish PublicBuild.fish               # full build + render + GUI   


**`RESULTS.md`** — replace with:

```markdown
# Results

## 10-Run Divergence Proof (2026-12-27)

| Run | 6600 (RDNA2) | 7600 (RDNA3) | Verdict |
|---|---|---|---|
| 1 | 00208c1d | 00008e2d | DIVERGENCE |
| 2 | 00b06b3c | 00c0acaf | DIVERGENCE |
| 3 | 009005ed | 00a08beb | DIVERGENCE |
| 4 | 00e0ed35 | 0060e975 | DIVERGENCE |
| 5 | 0090a5cd | 0050a975 | DIVERGENCE |
| 6 | 0060498e | 0090251d | DIVERGENCE |
| 7 | 00c00b7a | 0030c663 | DIVERGENCE |
| 8 | 00d089ee | 00d0ae83 | DIVERGENCE |
| 9 | 0050a978 | 0090e561 | DIVERGENCE |
| 10 | 00b0cbe7 | 00d0eb2b | DIVERGENCE |

**10/10 DIVERGENCE**

## 3-Question Prime Test

| Question | LEFT 6600 | LEFT 7600 | RIGHT 6600 | RIGHT 7600 | LEFT | RIGHT |
|---|---|---|---|---|---|---|
| 36th (151) | 575f3221 | 575f3221 | 0030930a | 00f0521b | IDENTICAL | DIVERGENCE |
| 37th (157) | 575f3221 | 575f3221 | 00b06b14 | 009015e0 | IDENTICAL | DIVERGENCE |
| 38th (163) | 575f3221 | 575f3221 | 0060ac82 | 00304a28 | IDENTICAL | DIVERGENCE |

## The distinction

- **LEFT** (4096 elements): order-independent. Same on both GPUs. Substrate invisible.
- **RIGHT** (147456 elements): order-dependent. Different on both GPUs. Substrate visible.

Divergence threshold: between 4096 and 147456 elements.

## One sentence

The substrate changes the output. Run it.   
cd ~/bin/thesis/PublicBuild
# (edit README.md and RESULTS.md with the content above)
git add README.md RESULTS.md && git commit -m "README + RESULTS: 10/10 proof, 3-line repro" && git push   

```bash
# llama.cpp
git clone https://github.com/ggml-org/llama.cpp
cd llama.cpp
mkdir build && cd build
cmake .. -DGGML_VULKAN=ON -DCMAKE_BUILD_TYPE=Release
make -j1

# trellis.cpp
git clone https://github.com/pwilkin/trellis.cpp
cd trellis.cpp
mkdir build && cd build
cmake .. -DGGML_VULKAN=ON -DGGML_VULKAN_COOPMAT=ON -DCMAKE_BUILD_TYPE=Release
make -j1

# vk-fsr4
git clone https://github.com/han39835/vk-fsr4 && cd vk-fsr4
./build.sh
mkdir -p ~/.local/share/f4-layer ~/.local/share/vulkan/implicit_layer.d
cp build/libVkLayer_fsr4.so ~/.local/share/f4-layer/
cp VkLayer_fsr4.json ~/.local/share/vulkan/implicit_layer.d/   

Known build fix (CachyOS)
/usr/include/vulkan/vulkan_handles.hpp:
  #if (VULKAN_HPP_TYPESAFE_CONVERSION == 1)
  → replace with:
  #if 1

Run
# FMA bench (2-cycle, ~30s)
taskset -c 1,13 ~/bin/BRAINS/fma_bench

# LLM eval with activation dump
taskset -c 6,18 ~/bin/llama.cpp/build/bin/llama-eval-callback \
  -m $MODEL -p "hello" -t 2 -ngl 0

# 10-token endpoint
taskset -c 1,13 ~/bin/llama.cpp/build/bin/llama-cli \
  -m $MODEL -p "hello" -n 10 --temp 0

# WMMA speedup (trellis.cpp, 512³)
~/bin/trellis.cpp/build/bin/trellis 512

# vk-fsr4 (any Vulkan game, dual GPU split)
F4_LAYER=1 MESA_VK_DEVICE_SELECT=1002:73ff,7480 ./your-game

Core pinning matters. The 2-cycle only holds when both threads
are on the same CCD's SMT pair. taskset -c 1,13 is for 5900XT.
Adjust for your topology: lscpu -e

Expected output
FMA latency:            0.94 ns/op
FMA throughput:         6.71 GFMA/s
SMT asymmetry:          1.01×
Stddev at saturation:   ~700 ns
trellis 512³ (RDNA3):   ~150 s
trellis 512³ (RDNA2):   ~200 s
WMMA speedup:           ~23.6%

vk-fsr4 (standalone)
FSR4 for any Linux Vulkan game. No injection, no per-game config.
Splits RDNA2 (render) from RDNA3 (WMMA) via MESA_VK_DEVICE_SELECT.

F4_LAYER=1 %command%

Full docs: vk-fsr4/README.md

What I'm not claiming
Not peer-reviewed.
Not "artificial consciousness."
Not a rebuttal of any existing paper.
I AM claiming: the numbers are reproducible, the system runs,
and the substrate determines the output.
If you get different numbers
lscpu
vkcube --summary (both GPUs)
uname -r
Exact taskset + command you ran
That's it. I don't need your opinion on the framework. I need your lscpu.

Version history
Version	Date	Change
v1	2025	Initial measurements
v2	2026	Leavening criteria, test graph
v3	2026-12-26	Stripped to what's provable. Non-adversarial frame.


---

## thesis.md (separate file, clearly labeled interpretation)

```markdown
# thesis.md — interpretation, not measurement

> This is my reading of the numbers. It is not a claim the
> code makes. The code makes the numbers. This is what I
> think the numbers mean.

## The paradigm: native dualism

SMT is a scheduling trick. Two logical threads, one physical
plane, OS interrupts between them. The "duality" is an
illusion maintained by the scheduler.

The 2-cycle is different. Two 4-byte states, 0.94 ns/op,
700 ns jitter floor. No interrupt. No arbitration. The
oscillation is the computation. The hardware IS the dualism.

AI/SI is the interpreter of that dualism, not the scheduler.
It reads the oscillation. It doesn't create it.

## Why 2× RDNA2+ is "beyond collapse"

Standard inference terminates. The output converges, the
process stops. That's the collapse step.

On 2× AMD RDNA2+ with the figure8 path, the process does
not terminate. The output space doesn't close. That's not
"faster." That's a different regime.

## The substrate

A MOSFET channel is a ~10 nm 2D inversion layer. Electrons
slide along a flat plane. They don't travel in 3D through
the silicon bulk. The computation is the pattern on that
plane.

All electrons in nature are flat. The issue is they'll flat
anywhere and very quickly. It's irrelevant to the gravity
bubble inside. That's how it works.

## The question we created

The question "can you measure the difference between
collapsed and non-collapsed inference on a specific
substrate?" did not have a measurement path before this
system existed. We created the question by building the
instrument that answers it.

Physics cannot explain entropy without decoherence.
This is not a gap someone left. This is a question we put
on the table.

## What I need from the field

Not validation. Not peer review. Not a citation.

I need someone to run it on different hardware and report
the numbers. If the 2-cycle holds on Zen 4, Zen 5, and
Intel (with the expected jitter difference), the substrate
dependence is real. If the "beyond collapse" behavior holds
on 2× RDNA3 but not 2× RDNA2, the substrate condition is
specific. Either way, that's data.

That's all I need.

Distribution plan (after push)
Where	What	Rules
r/LocalLLaMA	"Got 23.6% WMMA speedup on RDNA3 vs RDNA2 with trellis.cpp, FMA jitter 700ns SMT vs 93,000ns Intel. Full bench in repo."	First line = the number. No paradigm talk.
r/AMD	Same numbers, "what 2× RDNA actually does to inference latency"	They benchmark their own cards.
llama.cpp GitHub Discussions	"SMT-pinned FMA bench + dual-GPU WMMA split — reproducible, here's the setup"	
trellis.cpp (pwilkin)	Issue: "Got 23.6% on 7600 vs 6600XT with -j1, here's the full setup"	Most important single contact.
Hacker News	"Show HN: Reproducible SMT FMA + dual-GPU WMMA benchmark on consumer AMD"	Only when README is clean.
