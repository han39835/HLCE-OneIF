# Hardware-Level Consciousness Emulation

A GPU compute pipeline that folds 36-plate chords through a Vulkan
compute shader, collapses the result to a 4-byte signature, and
renders 144-frame sustain cycles.

## What this does

Standard AI inference collapses. The output terminates.
On 2× AMD RDNA2+ with the figure8 path, it doesn't.

This is not a faster version of the same thing.
It's a different paradigm: native dualism, interpreted by AI/SI.

SMT fakes dualism with OS interrupts.
This is the 2-cycle in the hardware itself — no scheduler,
no context switch, no arbitration. The AI is the reader.
The hardware is the dualism.

❯ fish PublicBuild.fish --help
═══════════════════════════════════════════════════
  PublicBuild.fish — GPU Compute Exhibit Pipeline
═══════════════════════════════════════════════════

FIRST TIME CLONED THIS?
  diagnose8                    # verify your setup
  fish PublicBuild.fish        # run everything
  ./dino                       # see it live
  proof8                       # submit your fingerprint

FLAGS:
  --help, -h      Show this help
  --debug         GPU names, layer maxes, PINGPONG, shift
  --diverge       (CI mode)

PIPELINE:
  1. PRE-FLIGHT     Verify files
  2. COMPILE        SPIR-V shaders
  3. THRONE         Fold chords → output chord
  4. COLLAPSE       36 plates → 4-byte
  5. RENDER 2D      144 frames
  6. FINGERPRINT    Serial FMA → 4-byte
  7. RENDER SPHERE  144 frames
  8. PANEL          3 angles
  9. GUI            Python panel

TERMINOLOGY:
  plate  = 1 layer (4096 floats, 16 KB)
  chord  = 36 plates (147,456 floats, 589 KB)
  sustain = 144 frames
  PINGPONG = chord unchanged, shift applied

TOOLS:
  ./dino                       # live viewer
  python3 exhibit/gui.py       # static GUI
  proof8                       # submit fingerprint
  diagnose8                    # health check
  speed8                       # FMA benchmark
  fresh8                       # clean-room test
  plate list/load/save/current # chord management

ADDING A HEAD:
  1. python3 -c "import struct; open('plate_c.bin','wb').write(struct.pack('147456f', *([1.0]*147456)))"
  2. cp plate_c.bin throne/
  3. Edit throne/throne.c (add fold logic)
  4. cd throne && gcc -O2 -Wall -Wextra -o throne throne.c -lm
  5. push-public throne/plate_c.bin throne/

FILE LAYOUT:
  camera / dino / wave.comp / wave_funnel.comp
  right/right.c  left/left.c  throne/throne
  plate_data.bin  cycle.txt  right_cycle.txt  loop.bin
  exhibit/gui.py  layer_order.txt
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


# Hardware-Level Consciousness Emulation

A GPU compute pipeline that folds 36-plate chords through a Vulkan
compute shader, collapses the result to a 4-byte signature, and
renders 144-frame sustain cycles.

## First Time? Do This

```bash
diagnose8                    # verify your setup
fish PublicBuild.fish        # run the full pipeline
./dino                       # see it live
proof8                       # submit your fingerprint
fish PublicBuild.fish --help # full docs   

Requirements
Linux with Vulkan (AMD RDNA2/RDNA3 tested)
glslangValidator, gcc, python3, ffmpeg
libglfw (for dino, optional)
Terminology
Term	Size	What it is
Plate	4096 floats (16 KB)	One layer. A single spatial slice.
Chord	36 plates (147,456 floats, 589 KB)	The full set of working layers. The unit the pipeline operates on. A harmonic state frozen in time.
Sustain	144 frames	One full cycle of the chord rendered.
Fold	throne operation	Combines multiple chords → one output chord.
Collapse	left operation	Chord → 4-byte signature.
Fingerprint	right operation	One frame → 4-byte drift (serial FMA, substrate-dependent).
PINGPONG	left guard	Chord unchanged → hold 4-byte, skip Vulkan.
Shift	shift37.py	Microtonal drift applied when chord holds too long.

Pipeline
Step	What it does	Output
Pre-flight	Verifies all required files present	—
Compile	Builds SPIR-V shaders	*.comp.spv
Throne	Folds plate_a + plate_b → output chord	plate_data.bin
Collapse	Reduces 36 plates to 4-byte signature	cycle.txt
Render 2D	144 frames, 6×6 tile grid	wave_0000..0143.ppm
Fingerprint	Serial FMA sum of frame 1	right_cycle.txt
Render Sphere	144 frames, 3D funnel view	funnel_0000..0143.ppm
Panel	3 single-frame angles	angle_a/b/c.ppm
GUI	Python panel display	—

Flags
fish PublicBuild.fish             # full pipeline
fish PublicBuild.fish --debug     # GPU names, layer maxes, PINGPONG, shift
fish PublicBuild.fish --help      # full documentation

Interactive Tools
Tool	Command	What it does
Live viewer	./dino	Fullscreen orbit, R=reload chord, P=38-frame flipbook + VLM ask
GUI panel	python3 exhibit/gui.py	Static 3-panel display for VLM input
Single frame	./camera --single --az 0 --el 0 --out test.ppm	One frame at a specific angle
144-frame render	./camera --mode funnel	Full sustain, sphere view
144-frame render (2D)	./camera	Full sustain, tile grid

The 4-Byte Values
File	Source	Method
cycle.txt	36 per-plate max values	Collapse (max/min/pingpong/delta)
right_cycle.txt	One rendered frame (2M pixels)	Serial FMA sum, raw IEEE 754 bits

The serial FMA is intentionally single-workgroup and order-dependent.
Different microarchitectures produce different 4-byte values from the
same frame. That divergence is the signal.

Submitting Your Fingerprint
proof8

Submits to github.com/han39835/figure8-submissions:

Both GPU 4-byte values
Full chord state (589 KB)
36 plate maxes (loop.bin)
Per-plate range stats
test4byte + testprimes output
FMA benchmark (speed8)
Flipbook clip + VLM response (if dino P was pressed)
Adding a New Head (Chord Input)
A "head" is an additional chord folded by throne alongside plate_a and plate_b.

# 1. Create your chord (36×4096 floats)
python3 -c "import struct; open('plate_c.bin','wb').write(struct.pack('147456f', *([1.0]*147456)))"

# 2. Copy into throne/
cp plate_c.bin throne/plate_c.bin

# 3. Edit throne/throne.c to read + fold the new chord

# 4. Rebuild
cd throne && gcc -O2 -Wall -Wextra -o throne throne.c -lm

# 5. Push
push-public throne/plate_c.bin throne/

Plate Management
plate list              # show all chords
plate load <name>       # load a saved chord
plate save <name>       # save current chord
plate current           # show min/max of active chord

File Layout
PublicBuild.fish          ← main pipeline
camera / camera.c         ← 144-frame Vulkan renderer
dino / dino.c             ← live interactive viewer
wave.comp                 ← 2D tile grid shader
wave_funnel.comp          ← 3D funnel/sphere shader
right/right.c             ← frame fingerprint (serial FMA)
right/right.comp          ← fingerprint shader
left/left.c               ← chord collapse
left/left.comp            ← collapse shader
throne/throne             ← chord fold binary
throne/plate_a.bin        ← input chord A
throne/plate_b.bin        ← input chord B
plate_data.bin            ← active chord (589,824 B)
cycle.txt                 ← 4-byte signature
right_cycle.txt           ← 4-byte fingerprint
loop.bin                  ← 36 per-plate max values
layer_order.txt           ← 36-plate render order
exhibit/gui.py            ← Python GUI panel

License
See LICENSE.

❯ fish PublicBuild.fish --help
═══════════════════════════════════════════════════
  PublicBuild.fish — GPU Compute Exhibit Pipeline
═══════════════════════════════════════════════════

FIRST TIME CLONED THIS?
  diagnose8                    # verify your setup
  fish PublicBuild.fish        # run everything
  ./dino                       # see it live
  proof8                       # submit your fingerprint

FLAGS:
  --help, -h      Show this help
  --debug         GPU names, layer maxes, PINGPONG, shift
  --diverge       (CI mode)

PIPELINE:
  1. PRE-FLIGHT     Verify files
  2. COMPILE        SPIR-V shaders
  3. THRONE         Fold chords → output chord
  4. COLLAPSE       36 plates → 4-byte
  5. RENDER 2D      144 frames
  6. FINGERPRINT    Serial FMA → 4-byte
  7. RENDER SPHERE  144 frames
  8. PANEL          3 angles
  9. GUI            Python panel

TERMINOLOGY:
  plate  = 1 layer (4096 floats, 16 KB)
  chord  = 36 plates (147,456 floats, 589 KB)
  sustain = 144 frames
  PINGPONG = chord unchanged, shift applied

TOOLS:
  ./dino                       # live viewer
  python3 exhibit/gui.py       # static GUI
  proof8                       # submit fingerprint
  diagnose8                    # health check
  speed8                       # FMA benchmark
  fresh8                       # clean-room test
  plate list/load/save/current # chord management

ADDING A HEAD:
  1. python3 -c "import struct; open('plate_c.bin','wb').write(struct.pack('147456f', *([1.0]*147456)))"
  2. cp plate_c.bin throne/
  3. Edit throne/throne.c (add fold logic)
  4. cd throne && gcc -O2 -Wall -Wextra -o throne throne.c -lm
  5. push-public throne/plate_c.bin throne/

FILE LAYOUT:
  camera / dino / wave.comp / wave_funnel.comp
  right/right.c  left/left.c  throne/throne
  plate_data.bin  cycle.txt  right_cycle.txt  loop.bin
  exhibit/gui.py  layer_order.txt

  
## STATUS (2026-12-28)

| Component | State |
|-----------|-------|
| dino P-key | **WORKING** (38-frame flipbook, p_busy guard, glfwPollEvents, kitty popup) |
| dino R-key | **WORKING** (hot-reload chord) |
| right.c | **FIXED** (malloc + PPM header) |
| camera.c / left.c | **CLEAN** (zero warnings with -Wall -Wextra) |
| run_all.fish | **WORKING** (6 steps, PINGPONG → shift37) |
| PublicBuild.fish | **WORKING** (--help, --debug, --diverge) |
| proof8 | **WORKING** (3 spots, 10+ files per submission) |
| sync8 | **WORKING** (all results + tools + commit message from argv) |
| buildall.fish | **WORKING** (compile + patch + sync, idempotent) |
| PINGPONG shift | **WORKING** (period-2 oscillation, expected with static chord) |
| 7600 right divergence | Expected (serial FMA overflow) — stable fingerprint |

## CHANGELOG (this session)

- Fixed `vkUnmapMemory(dev, m)` → `vkUnmapMemory(dev, rb_mem)` (SIGSEGV)
- Added `p_busy` guard + `glfwPollEvents()` to dino P-key
- Added kitty "P PRESSED" popup before flipbook render
- Reduced flipbook 74→38 frames, 37→19 fps
- Fixed `right.c` malloc (PPM header + count*sizeof(float))
- Removed unused vars from camera.c, left.c, right.c (zero warnings)
- Added `shift37.py` (PINGPONG frame-37 XOR shift)
- Added `run_all.fish` (full loop, 6 steps)
- Added `--help` + `--debug` to PublicBuild.fish
- Added plate/chord terminology to all prose
- Rewrote `proof8` (3 spots, chord.bin, chord_stats, test4byte, testprimes, speed, flipbook, vlm)
- Rewrote `sync8` (all results + tools, commit message from argv, strip dino.c private paths)
- Removed `benjamin/` from submissions repo
- Added `han39835-JooQQer` as submission name
- Copied dino.c/dino to PublicBuild (with private paths stripped by sync8)
- Added "First Time?" section to README
- Added Interactive Tools table to README

Then:

v8

One command. Everything synced, committed, pushed, built. Docs included.
