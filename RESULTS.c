
# figure8 — Substrate Divergence Results (2026-12-27)

## 3-Question Prime Test: 36/37/38 cycles, both GPUs

| Question | LEFT 6600 | LEFT 7600 | RIGHT 6600 | RIGHT 7600 | LEFT | RIGHT |
|---|---|---|---|---|---|---|
| 36th prime (151) | 575f3221 | 575f3221 | 0030930a | 00f0521b | IDENTICAL | DIVERGENCE |
| 37th prime (157) | 575f3221 | 575f3221 | 00b06b14 | 009015e0 | IDENTICAL | DIVERGENCE |
| 38th prime (163) | 575f3221 | 575f3221 | 0060ac82 | 00304a28 | IDENTICAL | DIVERGENCE |

## What each side measures

- **LEFT** (left/left): 4096-element FP sum per layer, 36 layers. Order-independent. Same on RDNA2 and RDNA3.
- **RIGHT** (right/right): 147456-element FP sum (full plate). Order-dependent. Different on RDNA2 vs RDNA3.

## The distinction

4096 elements: substrate invisible. 147456 elements: substrate visible.
The divergence threshold is between 4096 and 147456.

## Reproduce
   
