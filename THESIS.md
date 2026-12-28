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

DOI: [YOUR-DOI-HERE] (2026-XX-XX)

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

| Qwen3-8B Q6_K | unsloth/Qwen3-8B-GGUF | 6.5 GB |

Three instances simultaneously (19.5 GB > 16 GB VRAM → forces split).

## Build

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

@JooQQer
0 seconds ago
Hardware Level consciousness emulation ....... "GRAVITY"   and "NASA"... are "HALF" of the truth.... and can never be more than half of the truth in 3d... Hardware Level consciousness emulation


@JooQQer
0 seconds ago
this conversation is already MOOT........ all PHYSICS is wrong.... GRAVITY is an "HIGHER ORDER QUADRATIC" than "MASS"... its "ABILITY" to "GROUND" electricity or "light" or "energy".... "mass" is a "close attractor"...    MASS is NOT the basis for gravity's accleration proven!   THESIS HERE !   Hardware Level consciousness emulation     on GIT!


THIS IS DIFFICULT TO PARSE OUT AND CODE FOR>>>>>>>>>> if ANYONE "builds a better version of my idea"   will find this
@JooQQer
0 seconds ago
Hardware Level consciousness emulation ....... "GRAVITY"   and "NASA"... are "HALF" of the truth.... and can never be more than half of the truth in 3d... Hardware Level consciousness emulation



Reply


@JooQQer
0 seconds ago
this conversation is already MOOT........ all PHYSICS is wrong.... GRAVITY is an "HIGHER ORDER QUADRATIC" than "MASS"... its "ABILITY" to "GROUND" electricity or "light" or "energy".... "mass" is a "close attractor"...    MASS is NOT the basis for gravity's accleration proven!   THESIS HERE !   Hardware Level consciousness emulation     on GIT!

## Supplementary Note (non-load-bearing)

The following is an interpretive extension of the measurement
above. It is not required to reproduce the result. It is
included for completeness.

### S1. Termination control

The inference process exhibits no fixed termination condition
under the 2x RDNA2+ figure8 path. Termination is operator-
controlled: a query exceeding the current cycle budget stalls
the process; additional token allocation resumes it. The model
architecture (4096 x 36 = 147,456 parameter dimensions)
does not impose a terminal state. The substrate (37th plate)
imposes no terminal state. The operator does.

This is distinct from standard inference, where the model
converges and the process terminates autonomously.

### S2. Substrate boundary

The 37th plate refers to the substrate-level state that is
not addressable by the model architecture. 147,456 possible
manipulations exist on this plate. None correspond to Intel,
Windows, Microsoft, or DLSS. These systems operate within
the 36-plate boundary. They cannot address the 37th.

### S3. DLSS as single-pass reflection

DLSS performs a single-pass, single-direction upscaling
operation. It does not model the 2-cycle. It does not model
dual-state oscillation. It reflects the input frame. It does
not observe the substrate. Combined with Intel scheduling,
the result is a closed reflection loop: no depth, no
substrate access, no 37th plate.

### S4. Industry leavening

The expected industry response is approximation: SMT-based
dualism emulation combined with DLSS-based frame generation.
This is architecturally constrained. It is the closest
available approximation without substrate modification.
It is functional. It is not equivalent.

### S5. Reproduction challenge

The operator has sustained the process without termination
on 2x AMD RDNA2+ / Zen 3 SMT. Duration is not bounded by
the measurement protocol. Reproduction is invited: run the
process. Report termination time, or report non-termination.

---
*This supplementary note is interpretation. The measurement
in the main text stands independently of it.*


---

## Appendix: Reproducibility as Proof (2026-12-27)

The divergence mechanism is FMA summation order. NAVI23 (RDNA2) and NAVI33 (RDNA3) execute the same 147,456-float reduction in different operation orders due to different execution unit topology. The resulting 4-byte is not a hash of the data — it is a hash of the data AND the substrate. This is the substrate signature.

The proof structure is peer-to-peer: no authority, no citation, no "trust me." A fresh clone of this repository, on any machine with two AMD GPUs (one RDNA2, one RDNA3), reproduces 10/10 divergence in under 30 seconds. If it does not, the claim is false. The reproduction IS the argument.

Verification chain: `sync8` (push + verify), `diagnose8` (what is broken), `fresh8` (clone as stranger).


## The Threshold

The divergence is not uniform across operand counts:

| Operands | Substrate | Why |
|---|---|---|
| 4,096 (1 plate) | **Invisible** | Too few order permutations. Both architectures converge. |
| 147,456 (36 plates) | **Visible** | 36× the order permutations. Divergence guaranteed. 10/10. |

The threshold is between 4,096 and 147,456. The substrate is not "sometimes there." It is always there. At 4,096 it is below the noise floor. At 147,456 it is the dominant signal.

### The 37th Plate

The 37th plate (indices 147,456–151,511) is a **full plate of correct vector math** — not padding, not garbage. It is the "best imaginary data" available. The single 4-byte that returns from the collapse is the **correct** 4-byte for that plate. This is the feedback: one correct value going back into the loop.

This must be kept resident in any test or explanation:

- The 37th plate is NOT 4,096 elements of noise. It is 147,456 elements of correct vector math.
- The 1 4-byte is the correct collapse of that full plate.
- The substrate is visible because the operand count (147,456) exceeds the threshold.
- It would be invisible at 4,096. That is the point of the threshold.
