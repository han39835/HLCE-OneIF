# figure8 — Substrate Divergence Results (2026-12-27)

## 1. 10-Run Divergence Proof (sync8)

| Run | 6600 (RDNA2) | 7600 (RDNA3) |
|---|---|---|
| 1 | 00705097 | 0020d6e2 |
| 2 | 00a0251d | 00c06990 |
| 3 | 00c093e2 | 0090a5db |
| 4 | 0050495a | 0030afd5 |
| 5 | 006049c7 | 006049fa |
| 6 | 00904e35 | 00504905 |
| 7 | 006069cb | 00b06bc4 |
| 8 | 001078db | 00a00b0b |
| 9 | 0090c51b | 0000aa34 |
| 10 | 0050c962 | 00904593 |

**10/10 DIVERGENCE — SUBSTRATE CONFIRMED**

## 2. 3-Question Prime Test (36/37/38 cycles)

Both GPUs. See `testprimes.fish` for repro.

## 3. Fresh Clone Verification (fresh8)

`fresh8` clones from GitHub to a temp dir, runs `--diverge`, deletes temp dir.

Result: **PASS** (clean clone works, 10/10 from scratch)

---

Reproduce everything: `sync8`
