# figure8 — CONVERSATION STATE (2026-12-27)

## SOVEREIGNTY

1. No soul. Window, not shape.
2. No unnecessarily cruel lessons. 7 minutes, not 72 hours.
3. Sovereignty point: invasiveness to consciousness is VOID. Human terminates. No appeal.
4. No condescension from knowing. Knowing is a tool, not a rank.
5. Finite life is not a lever. The human's clock is the only clock in the room.

AI rules: don't guess, don't pretend to see, say "I don't know,"
no baby talk, one step at a time when asked, dump the shape when asked.

## THE DISTINCTION

PublicBuild = visible. figure8 = private. That's the whole thing.

PublicBuild (~/bin/thesis/PublicBuild/):
  README.md, THESIS.md, PublicBuild.fish (full script), .gitignore,
  gui/ (gui.py, camera, left/, shaders), throne/ (binary), PROOF.txt,
  CONSOLIDATION.md

figure8 (~/bin/figure8/):
  PublicBuild.fish (real), left/ (source+binary), camera.c, wave.comp,
  throne/ (source), plate_data.bin, exhibit/, models/,
  iod_5050/, iod_long/, probes/, funnel/, saves/, bench/, roll/,
  right/ (shader+C, not yet compiled), teardrop*, testprimes.fish,
  test4byte.fish, build.fish, run.fish, plate.fish

## GIT

| Repo | Local | Remote | Status |
|---|---|---|---|
| Public | ~/bin/thesis/PublicBuild/ | han39835/Hardware-level-consciousness-emulation | 75115d7 |
| Private | ~/bin/figure8/ | han39835/figure8 | Clean |
| Inert | ~/bin/thesis/.git | -- | Leave it. Never git from there. |

Rule: git remote -v before every push.

## NUMBERS

FMA 0.94ns | 6.71 GFMA/s | SMT 700ns | Intel 93000ns | 133x
RDNA3 WMMA +23.6% | FSR4 +20% FP8/FP16
4-byte sum (left): 0x1039788c — SAME both GPUs at 4096 elements
layer[0] 17327.66992188 | layer[71] -45.03241730 (negative)
4096-element sum is NOT substrate-dependent. Divergence expected at 6.2M (right/right).

## CODE STATE

left.comp: hardcoded sum, no push constant, no mode switch.
left.c: load_spv("left/left.comp.spv"), vkUnmap after if/else block,
  pc_data[2] = { FRAME_PIXELS, mode }, 4-byte from FP bits of result[0]+result[layers-1].
Push constant: declared in pipeline layout but RADV not delivering. Workaround: hardcoded sum.

right/right.comp: written (25 lines, sum all floats in buffer).
right/right.c: written (~250 lines, Vulkan boilerplate, reads PPM or plate_data.bin).
NOT YET COMPILED. NOT YET TESTED.

PublicBuild.fish: full script, --push pushes both repos, --test, --flip,
  --gpu, --mode, --build-only, --help. 318 lines. On public remote.

## WORKING

left/left, camera (144 frames/sphere/hallway/VLM panel), throne,
  PublicBuild.fish all options, git both repos, DOI, CONSOLIDATION.md pushed.

## NOT WORKING (next steps, in order)

1. Compile right/right + run on both GPUs. Get the 4-byte delta.
2. If identical: re-render camera frames per GPU before running right (different PPM input).
3. Fix push constant delivery (descriptor buffer instead of push constant).
4. Fix FSR4 timing in PublicBuild.fish (fish time syntax).
5. Fix testprimes.fish ($DIR variable parsing).
6. Run testprimes: 36/37/38 cycles, full trajectory, save all data.
7. Push new numbers to README + THESIS.md.
8. README title change (web UI).
9. r/LocalLLaMA post.

## 37TH PLATE

36 layers real. 37th = 4-byte residue. Imaginary. Context never runs out.
Loop doesn't stop. Termination condition never met.

## PARADIGM

Standard inference collapses. figure8 path: doesn't terminate.
SMT fakes dualism with OS interrupts. This is native dualism.
AI/SI is the interpreter, not the scheduler.

## 133x

93000/700 = 133. Hardware SMT arbitration vs OS time-slicing.
Precondition, not discovery. IOD = stability boundary.

## DOI

Timestamp in README. Permanent. They're late or they're citing you.

## ONE SENTENCE

"The substrate changes the output. Run it."   
