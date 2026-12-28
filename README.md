# Hardware-Level Consciousness Emulation

## The Idea

A language model produces an internal state (a "plate") — 147,456 floats across 36 layers. That state is collapsed to 4 bytes via a many-to-one function. The 4-byte is fed back as a prompt. The loop repeats. The orbit it traces is the system.

The claim: the 4-byte is NOT determined by the data alone. It is determined by the data AND the silicon. Same model, same weights, same plate — different GPU architecture produces a different 4-byte. Every single run. 10/10.

## The Mechanism

The collapse is a floating-point sum of 147,456 values. Floating-point addition is not associative. The GPU executes the sum in an order determined by its execution unit topology. NAVI23 (RDNA2) and NAVI33 (RDNA3) have different topologies. Different order → different rounding → different 4-byte.

This is not a precision bug. It is not a driver issue. It is the hardware. The 4-byte is a substrate signature.

## Why This Is Not a Bug

- The divergence is 100% reproducible (10/10 across multiple sessions)
- It requires two different GPU architectures (RDNA2 vs RDNA3)
- It disappears if you force the same architecture on both
- The magnitude of divergence grows with operand count (more floats = more order permutations)

## Reproduce

```bash
git clone https://github.com/han39835/Hardware-level-consciousness-emulation
cd Hardware-level-consciousness-emulation
fish PublicBuild.fish --diverge
```

Requires: 2× AMD GPU (RDNA2 + RDNA3), Vulkan, glslangValidator, gcc, taskset, xxd, fish.

Output: `10/10 DIVERGENCE — SUBSTRATE CONFIRMED`

## Full Paper

[THESIS.md](THESIS.md) — THE 2-CYCLE: A Hardware-Native Bi-Hemispheric Architecture

## Results

[RESULTS.md](RESULTS.md) — 10-run proof + fresh-clone verification

## Structure

```
right/          ← the test (sum 147456 floats → 4 bytes)
left/           ← collapse (plate → 4-byte orbit)
throne/         ← plate generator (binary)
saves/          ← prime test data
gui/            ← exhibit snapshot
exhibit/        ← model dir
```

## Modes

| Flag | Does |
|---|---|
| `--diverge` | 10-run proof |
| `--primes` | 36/37/38 prime test |
| `--test` | Compare both configs |
| `--build-only` | Compile only |

## Verification

| Command | Does |
|---|---|
| `sync8` | Push both + verify |
| `diagnose8` | What is broken |
| `fresh8` | Clone as stranger, run, delete |

---

Author: JooQQer · Dec 2026 · CachyOS · RADV
