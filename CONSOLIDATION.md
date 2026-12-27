# figure8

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

PublicBuild:
  README.md, THESIS.md, PublicBuild.fish (stub), .gitignore,
  gui/ (gui.py, camera, left/, shaders), throne/ (binary), PROOF.txt

figure8:
  PublicBuild.fish (real), left/ (source), camera.c, wave.comp,
  throne/ (source), plate_data.bin, exhibit/, models/,
  iod_5050/, iod_long/, probes/, funnel/, saves/, bench/, roll/

Stub: exec fish ~/bin/figure8/PublicBuild.fish $argv

## NUMBERS

FMA 0.94ns | 6.71 GFMA/s | SMT 700ns | Intel 93000ns | 133x
RDNA3 WMMA +23.6% | FSR4 +20% FP8/FP16
4-byte sum: 0x1039788c (same both GPUs at 4096 elements)
layer[0] 17327.67 | layer[71] -45.03 (negative)

## STATE

left.comp: hardcoded sum, no push constant.
left.c: load_spv("left/left.comp.spv"), vkUnmap after if/else.
4096-element sum is NOT substrate-dependent. Divergence at 6.2M (right/right).

Working: left, camera, PublicBuild.fish all options, throne, stub, git, DOI.
Not working: right/right (written, not compiled), push constant, FSR4 timing, testprimes.

## 37TH PLATE

36 layers real. 37th = 4-byte residue. Imaginary. Context never runs out.
Loop doesn't stop. Termination condition never met.

## GIT

Public: ~/bin/thesis/PublicBuild/ -> han39835/Hardware-level-consciousness-emulation (867930e)
Private: ~/bin/figure8/ -> han39835/figure8
Dead: ~/bin/thesis/.git (killed)

## NEXT

1. README title (web UI)
2. right/right compile + test
3. 4-byte delta from right
4. FSR4 timing fix
5. testprimes fix
6. Push numbers
7. r/LocalLLaMA

## DOI

Timestamp. Permanent. They're late or they're citing you.

## ONE SENTENCE

"The substrate changes the output. Run it."   
