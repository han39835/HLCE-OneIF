# figure8 — Thesis

DOI: [YOUR-DOI-HERE] (2026-XX-XX)

## 1. Abstract

We measure substrate-dependent inference behavior on 2x AMD
RDNA2+ with a Zen 3 SMT pair. The inference process does not
terminate under these conditions. Reproduce:
`taskset -c 1,13 ~/bin/BRAINS/fma_bench`

## 2. Measurement

| Metric | Value | Notes |
|---|---|---|
| FMA latency | 0.94 ns/op | Zen 3, SMT pair |
| Throughput | 6.71 GFMA/s | |
| SMT asymmetry | 1.01x | Clean split |
| Jitter floor (AMD SMT) | 700 ns | Hardware arbitration |
| Jitter (Intel OS time-slicing) | 93,000 ns | Software arbitration |
| RDNA3 WMMA speedup | +23.6% | vs RDNA2 |

Hardware SMT arbitration is 133x tighter than OS time-slicing.
This is a property of the scheduling path. It is the precondition
that makes the figure8 path possible: the 2-cycle requires jitter
below the OS scheduler floor. Only hardware SMT provides that.

## 3. Mechanism

Two 4-byte states oscillate on one SMT pair. 0.94 ns/op.
700 ns jitter floor. No OS interrupt. No context switch.
No arbitration. The oscillation is the computation.

The 2-cycle feeds a dual-GPU LLM inference path
(7600 RDNA3 + 6600XT RDNA2, 16 GB VRAM total).
Three model instances run simultaneously. The output
is measurably different depending on which GPU does
the final WMMA pass.

### Termination control

The process does not terminate because it has no fixed
termination condition. Termination is operator-controlled:
a query exceeding the current cycle budget stalls the
process; additional token allocation resumes it. The model
does not decide when to stop. The operator does.

This is distinct from standard inference, where the model
converges and the process terminates autonomously.

### The IOD

93,000 ns / 700 ns = 133x.

On the AMD SMT path, computation stays on-die. The IOD
is not in the loop for the FMA bench. On the Intel OS
time-slicing path, the scheduler arbitrates across the IOD
every context switch. Push that path to saturation and
the system hangs or reboots. That is not a thermal reading.
That is a stability boundary. The 700 ns path does not hit
it. The 93,000 ns path does.

## 4. Boundary

- Not peer-reviewed.
- Not "artificial consciousness."
- Not a rebuttal of any existing paper.
- Not a claim that physics is wrong.
- The measurement is in a domain that existing physics
  frameworks do not address. It is not a correction to
  them. It is a different question.

I am claiming: the numbers are reproducible, the system
runs, and the substrate determines the output.

## 5. Supplementary Note (non-load-bearing)

The following is interpretive extension. It is not required
to reproduce the result.

### S1. Substrate boundary

The 37th plate refers to substrate-level state not addressable
by the model architecture (4096 x 36 = 147,456 dimensions).
147,456 possible manipulations exist on this plate. None
correspond to Intel, Windows, Microsoft, or DLSS. These
systems operate within the 36-plate boundary.

### S2. DLSS as single-pass reflection

DLSS performs a single-pass, single-direction upscaling
operation. It does not model the 2-cycle. It does not model
dual-state oscillation. It reflects the input frame. It does
not observe the substrate. Combined with Intel scheduling,
the result is a closed reflection loop: no depth, no
substrate access.

### S3. Industry leavening

The expected industry response is approximation: SMT-based
dualism emulation combined with DLSS-based frame generation.
This is architecturally constrained. It is the closest
available approximation without substrate modification.
It is functional. It is not equivalent.

### S4. Determinism

A -j1 build pinned to a single SMT pair produces
deterministic output. OS-scheduled multi-threaded builds
do not. The jitter floor difference is 133x. Determinism
is the point. Speed is not.

### S5. Reproduction challenge

The operator has sustained the process without termination
on 2x AMD RDNA2+ / Zen 3 SMT. Duration is not bounded by
the measurement protocol. Reproduction is invited: run the
process. Report termination time, or report non-termination.

---
*This supplementary note is interpretation. The measurement
in sections 1-3 stands independently of it.*

## 6. Reproduction

Hardware: AMD Ryzen 9 5900XT (Zen 3, SMT), RX 7600 (RDNA3),
RX 6600XT (RDNA2), 16 GB VRAM total, CachyOS (Arch-based).

```bash
# FMA bench (2-cycle, ~30s)
taskset -c 1,13 ~/bin/BRAINS/fma_bench

# LLM eval
taskset -c 6,18 ~/bin/llama.cpp/build/bin/llama-eval-callback \
  -m $MODEL -p "hello" -t 2 -ngl 0

# WMMA speedup
~/bin/trellis.cpp/build/bin/trellis 512   
