# Hardware-Level Consciousness Emulation

The substrate determines the output. Same model, same weights, different card → different 4-byte. 10/10.

## Reproduce

```bash
git clone https://github.com/han39835/Hardware-level-consciousness-emulation
cd Hardware-level-consciousness-emulation
fish PublicBuild.fish --diverge
```

Requires: 2× AMD GPU (RDNA2 + RDNA3), Vulkan, glslangValidator, gcc, taskset, xxd, fish.

Output: `10/10 DIVERGENCE — SUBSTRATE CONFIRMED`

## Mechanism

FMA summation of 147,456 floats (36 layers × 4096) executes in different orders on NAVI23 vs NAVI33 silicon. The 4-byte result is the substrate signature. Not a precision issue. Not a driver issue. Operation order on different execution units.

## Peer Principle

The proof is the reproduction. No authority required. 30 seconds from clone. If it prints 10/10, it is true. If it does not, run `diagnose8`.

## Results

See [RESULTS.md](RESULTS.md) for the full 10-run proof + fresh-clone verification.

## Paper

Full thesis: [THESIS.md](THESIS.md)

## Structure

```
right/          ← the test (sum 147456 floats → 4 bytes)
left/           ← collapse (plate → 4-byte orbit)
throne/         ← plate generator (binary, committed)
saves/          ← prime test data (q36/q37/q38)
gui/            ← exhibit snapshot (wave, funnel, teardrop)
exhibit/        ← model dir (GGUFs not committed)
```

## Modes

| Flag | Does |
|---|---|
| `--diverge` | 10-run 6600 vs 7600 proof |
| `--primes` | 36/37/38 prime test |
| `--test` | Run both configs, compare 4-byte delta |
| `--build-only` | Compile only |

## Verification Chain

| Command | Does |
|---|---|
| `sync8` | Push both repos + verify 10/10 |
| `diagnose8` | What is broken (if sync8 fails) |
| `fresh8` | Clone from GitHub as a stranger, run, delete |

---

Author: JooQQer · Dec 2026 · CachyOS · RADV
