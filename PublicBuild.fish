#!/usr/bin/env fish
# PublicBuild.fish — figure8 build + run + push
# One file. Lives in ~/bin/figure8/. Copy to PublicBuild if you want it there.
#
# Usage:
#   fish PublicBuild.fish                          # default: 7600 compute, 6600 render, sum
#   fish PublicBuild.fish --gpu 6600               # 6600 compute, 7600 render
#   fish PublicBuild.fish --flip                   # swap COMPUTE and RENDER
#   fish PublicBuild.fish --mode 0                 # MAX mode (order-independent)
#   fish PublicBuild.fish --mode 1                 # SUM mode (substrate-dependent)
#   fish PublicBuild.fish --test                   # run both configs, compare 4-byte delta
#   fish PublicBuild.fish --build-only             # compile only, don't run
#   fish PublicBuild.fish --push                   # push both repos (public + private)
#   fish PublicBuild.fish --primes                 # run 36/37/38 prime test, full data
#   fish PublicBuild.fish --help
#
# Roles:
#   COMPUTE = GPU that runs left/left (4-byte collapse)
#   RENDER  = GPU that runs camera (144-frame render)
#   BUILD   = GPU the SPIR-V->native compile targets (set by --gpu)
#
# Default: COMPUTE=7600, RENDER=6600, BUILD=7600, MODE=1

set -l FIG8 ~/bin/figure8
cd $FIG8
set -e fish_glob

# === PARSE OPTIONS ===
set -l COMPUTE 7600
set -l RENDER 6600
set -l BUILD 7600
set -l MODE 1
set -l TEST 0
set -l BUILD_ONLY 0
set -l DO_PUSH 0
set -l PRIMES 0

for i in (seq 1 (count $argv))
    switch $argv[$i]
        case --flip
            set -l tmp $COMPUTE
            set COMPUTE $RENDER
            set RENDER $tmp
        case --gpu
            set BUILD $argv[(math $i + 1)]
            set COMPUTE $BUILD
        case --mode
            set MODE $argv[(math $i + 1)]
        case --test
            set TEST 1
        case --build-only
            set BUILD_ONLY 1
        case --push
            set DO_PUSH 1
        case --primes
            set PRIMES 1
        case --help
            echo "fish PublicBuild.fish [--gpu 7600|6600] [--flip] [--mode 0|1] [--test] [--build-only] [--push] [--primes]"
            echo ""
            echo "Options:"
            echo "  --gpu        7600 or 6600. Sets BUILD target AND COMPUTE. Default: 7600"
            echo "  --flip       swap COMPUTE and RENDER"
            echo "  --mode       0=max (order-independent), 1=sum (substrate-dependent)"
            echo "  --test       run both configs, print 4-byte delta"
            echo "  --build-only compile left+camera only, skip throne/render/GUI"
            echo "  --push       push both repos (public + private)"
            echo "  --primes     run 36/37/38 prime test (both GPUs, full data save)"
            echo ""
            echo "Examples:"
            echo "  fish PublicBuild.fish                          # 7600 computes, 6600 renders, sum"
            echo "  fish PublicBuild.fish --gpu 6600               # 6600 computes, 7600 renders"
            echo "  fish PublicBuild.fish --flip                   # 6600 computes, 7600 renders"
            echo "  fish PublicBuild.fish --mode 0                 # MAX mode"
            echo "  fish PublicBuild.fish --flip --mode 1          # flipped + sum"
            echo "  fish PublicBuild.fish --test                   # run both, compare 4-byte delta"
            echo "  fish PublicBuild.fish --gpu 6600 --build-only  # compile for 6600 only"
            echo "  fish PublicBuild.fish --test --push            # test, then push both repos"
            echo "  fish PublicBuild.fish --primes                 # 3-question prime test"
            echo "  fish PublicBuild.fish --primes --push          # prime test, then push"
            echo ""
            echo "Roles:"
            echo "  COMPUTE = GPU that runs left/left (4-byte collapse)"
            echo "  RENDER  = GPU that runs camera (144-frame render)"
            echo "  BUILD   = GPU that the SPIR-V->native compile targets"
            echo "  Default: COMPUTE=7600, RENDER=6600, BUILD=7600, MODE=1"
            exit 0
    end
end

# === PRE-FLIGHT CHECKS ===
set -l errors 0

if not test -f left/left.c
    echo "MISSING: left/left.c"
    set errors (math $errors + 1)
end
if not test -f left/left.comp
    echo "MISSING: left/left.comp"
    set errors (math $errors + 1)
end
if not test -f camera.c
    echo "MISSING: camera.c"
    set errors (math $errors + 1)
end
if not test -f wave.comp
    echo "MISSING: wave.comp"
    set errors (math $errors + 1)
end
if not test -f wave_funnel.comp
    echo "MISSING: wave_funnel.comp"
    set errors (math $errors + 1)
end
if not test -f fma_bench.c
    echo "MISSING: fma_bench.c"
    set errors (math $errors + 1)
end
if not test -f throne/throne.c
    echo "MISSING: throne/throne.c"
    set errors (math $errors + 1)
end
if not test -f right/right.c
    echo "MISSING: right/right.c"
    set errors (math $errors + 1)
end
if not test -f right/right.comp
    echo "MISSING: right/right.comp"
    set errors (math $errors + 1)
end
if not test -d exhibit/models/
    echo "MISSING: exhibit/models/ (GGUF files)"
    set errors (math $errors + 1)
end

set -l gguf (ls exhibit/models/*.gguf 2>/dev/null)
if test -z "$gguf"
    echo "MISSING: no .gguf files in exhibit/models/"
    set errors (math $errors + 1)
end

set -l mmproj (ls exhibit/models/mmproj*.gguf 2>/dev/null)
if test -z "$mmproj"
    echo "MISSING: no mmproj*.gguf in exhibit/models/"
    set errors (math $errors + 1)
end

for tool in glslangValidator gcc ffmpeg python3 taskset xxd
    if not command -q $tool
        echo "MISSING: $tool (not in PATH)"
        set errors (math $errors + 1)
    end
end

if not command -q vulkaninfo
    echo "WARNING: vulkaninfo not found. Vulkan may not be installed."
end

if test $MODE != "0" -a $MODE != "1"
    echo "ERROR: --mode must be 0 or 1. Got: $MODE"
    set errors (math $errors + 1)
end

if test $COMPUTE = $RENDER
    echo "ERROR: COMPUTE and RENDER cannot be the same GPU. Both are: $COMPUTE"
    set errors (math $errors + 1)
end

if test $BUILD != "7600" -a $BUILD != "6600"
    echo "ERROR: --gpu must be 7600 or 6600. Got: $BUILD"
    set errors (math $errors + 1)
end

if test $errors -gt 0
    echo ""
    echo "PRE-FLIGHT FAILED: $errors error(s). Fix the above and re-run."
    echo "Run with --help for usage."
    exit 1
end

echo "pre-flight OK"

set -x FIG8_GPU $COMPUTE
set -x FIG8_RENDER_GPU $RENDER
set -x FIG8_MODE $MODE

echo "============================================"
echo "  BUILD:   $BUILD"
echo "  COMPUTE: $COMPUTE"
echo "  RENDER:  $RENDER"
echo "  MODE:    $MODE (0=max, 1=sum)"
echo "============================================"

# === CLEAN ===
echo "=== CLEAN ==="
rm -f wave_*.ppm funnel_*.ppm angle_*.ppm *.spv left/*.spv right/*.spv 2>/dev/null
rm -f exhibit/wave_tiles.mkv exhibit/wave_funnel.mp4 exhibit/wave_sphere.mp4 exhibit/vlm_3page.png 2>/dev/null
rm -f cycle.txt cycle_prev.txt plate_hash.bin right_cycle.txt 2>/dev/null
echo "clean OK"

# === COMPILE (targeting $BUILD GPU, j1) ===
echo "=== COMPILE (target: $BUILD, j1) ==="
taskset -c 1 glslangValidator -V -o wave.comp.spv wave.comp; or begin; echo "wave.comp FAIL"; exit 1; end
taskset -c 1 glslangValidator -V -o wave_funnel.comp.spv wave_funnel.comp; or begin; echo "wave_funnel FAIL"; exit 1; end
taskset -c 1 glslangValidator -V -o left/left.comp.spv left/left.comp; or begin; echo "left FAIL"; exit 1; end
taskset -c 1 gcc -O2 -o left/left left/left.c -lvulkan -lm; or begin; echo "left FAIL"; exit 1; end
taskset -c 1 gcc -O2 -o camera camera.c -lvulkan -lm; or begin; echo "camera FAIL"; exit 1; end
taskset -c 1 gcc -O2 -o fma_bench fma_bench.c -lpthread -lm; or begin; echo "fma_bench FAIL"; exit 1; end
taskset -c 1 glslangValidator -V -o right/right.comp.spv right/right.comp; or begin; echo "right.comp FAIL"; exit 1; end
taskset -c 1 gcc -O2 -o right/right right/right.c -lvulkan -lm; or begin; echo "right FAIL"; exit 1; end
echo "compile OK (target: $BUILD)"

# === BUILD-ONLY: stop here ===
if test $BUILD_ONLY = 1
    echo "build-only: done. Binaries compiled for $BUILD."
    if test $DO_PUSH = 1
        echo "=== PUSH ==="
        git -C ~/bin/figure8 push 2>&1
        git -C ~/bin/thesis/PublicBuild push 2>&1
        echo "push OK (both)"
    end
    exit 0
end

# === PRIMES: run test, stop ===
if test $PRIMES = 1
    echo "=== PRIMES TEST (36/37/38) ==="
    fish testprimes.fish
    if test $DO_PUSH = 1
        echo "=== PUSH ==="
        git -C ~/bin/figure8 push 2>&1
        git -C ~/bin/thesis/PublicBuild push 2>&1
        echo "push OK (both)"
    end
    exit 0
end

# === THRONE ===
echo "=== THRONE ==="
cd throne && gcc -O2 -o throne throne.c && ./throne && cd ..
cp throne/throne.bin plate_data.bin
echo "throne OK"

# === INTEL FLAG ===
if test -f "intel.flag"
    echo "Intel mode: 36->72 (each plate duplicated in sequence)"
    python3 -c "
import struct
data = open('throne/throne.bin','rb').read()
floats = struct.unpack('147456f', data)
plates = [floats[i*4096:(i+1)*4096] for i in range(36)]
doubled = []
for p in plates:
    doubled.extend(p)
    doubled.extend(p)
open('throne/throne_intel.bin','wb').write(struct.pack('294912f', *doubled))
print(f'  intel: {len(doubled)} floats = 72 plates (36x2)')
"
    cp throne/throne_intel.bin plate_data.bin
else
    cp throne/throne.bin plate_data.bin
end

# === COLLAPSE (COMPUTE GPU) ===
echo "=== COLLAPSE ($COMPUTE) ==="
taskset -c 1,13 ./left/left 2>&1
cp cycle.txt cycle_$COMPUTE.txt 2>/dev/null
printf '%s hex: ' $COMPUTE
xxd -p cycle_$COMPUTE.txt | tr -d '\n'
printf '\n'
echo "collapse OK"

# === SAVE ===
mkdir -p saves/$COMPUTE
cp cycle.txt saves/$COMPUTE/cycle.txt 2>/dev/null
cp loop.bin saves/$COMPUTE/loop.bin 2>/dev/null
cp throne/throne.bin saves/$COMPUTE/throne.bin 2>/dev/null

# === RENDER 2D (RENDER GPU) ===
echo "=== RENDER 2D ($RENDER) ==="
taskset -c 1,13 ./camera 2>&1
ffmpeg -y -framerate 10 -i wave_%04d.ppm -c:v libx264 -pix_fmt yuv420p exhibit/wave_tiles.mkv 2>/dev/null
echo "2D OK"

# === RIGHT (frame sum, COMPUTE GPU) ===
echo "=== RIGHT ($COMPUTE) ==="
taskset -c 1,13 ./right/right 2>&1
cp right_cycle.txt right_$COMPUTE.txt 2>/dev/null
printf '%s right 4B: ' $COMPUTE
xxd -p right_$COMPUTE.txt | tr -d '\n'
printf '\n'
echo "right OK"

# === RENDER SPHERE (RENDER GPU) ===
echo "=== RENDER SPHERE ($RENDER) ==="
taskset -c 1,13 ./camera --mode funnel --az 0.785 --el 0.0 2>&1
ffmpeg -y -framerate 10 -i funnel_%04d.ppm -c:v libx264 -pix_fmt yuv420p exhibit/wave_funnel.mp4 2>/dev/null
rm -f funnel_*.ppm 2>/dev/null
echo "sphere OK"

# === RENDER HALLWAY (RENDER GPU) ===
echo "=== RENDER HALLWAY ($RENDER) ==="
taskset -c 1,13 ./camera --mode funnel --el 0.5 2>&1
ffmpeg -y -framerate 10 -i funnel_%04d.ppm -c:v libx264 -pix_fmt yuv420p exhibit/wave_sphere.mp4 2>/dev/null
rm -f funnel_*.ppm 2>/dev/null
echo "hallway OK"

# === VLM PANEL (RENDER GPU) ===
echo "=== VLM PANEL ($RENDER) ==="
./camera --single --mode funnel --az 0.0 --el 0.0 --out angle_a.ppm 2>/dev/null
./camera --single --mode funnel --az 1.0 --el 0.0 --out angle_b.ppm 2>/dev/null
./camera --single --mode funnel --az 2.0 --el 0.0 --out angle_c.ppm 2>/dev/null
ffmpeg -y -i angle_a.ppm -i angle_b.ppm -i angle_c.ppm -filter_complex "[0:v]scale=1920:-1[a];[1:v]scale=1920:-1[b];[2:v]scale=1920:-1[c];[a][b][c]vstack=inputs=3" -update 1 exhibit/vlm_3page.png 2>/dev/null
rm -f angle_*.ppm 2>/dev/null
echo "panel OK"

# === GUI ===
echo "=== GUI ==="
python3 exhibit/gui.py

# === TEST MODE: run flipped, compare ===
if test $TEST = 1
    echo ""
    echo "============================================"
    echo "  TEST: running flipped config"
    echo "  COMPUTE: $RENDER  RENDER: $COMPUTE"
    echo "============================================"
    set -x FIG8_GPU $RENDER
    set -x FIG8_RENDER_GPU $COMPUTE
    rm -f cycle.txt
    taskset -c 1,13 ./left/left 2>&1
    cp cycle.txt cycle_$RENDER.txt 2>/dev/null
    printf '%s hex: ' $RENDER
    xxd -p cycle_$RENDER.txt | tr -d '\n'
    printf '\n'

    taskset -c 1,13 ./right/right 2>&1
    cp right_cycle.txt right_$RENDER.txt 2>/dev/null
    printf '%s right 4B: ' $RENDER
    xxd -p right_$RENDER.txt | tr -d '\n'
    printf '\n'

    echo ""
    echo "============================================"
    echo "  4-BYTE DELTA"
    echo "============================================"
    set -l a (xxd -p cycle_$COMPUTE.txt | tr -d '\n')
    set -l b (xxd -p cycle_$RENDER.txt | tr -d '\n')
    printf '%s left:  %s\n' $COMPUTE $a
    printf '%s left:  %s\n' $RENDER $b
    if test $a != $b
        echo "LEFT: DIVERGENCE"
    else
        echo "LEFT: IDENTICAL"
    end

    set -l ra (xxd -p right_$COMPUTE.txt | tr -d '\n')
    set -l rb (xxd -p right_$RENDER.txt | tr -d '\n')
    printf '%s right: %s\n' $COMPUTE $ra
    printf '%s right: %s\n' $RENDER $rb
    if test $ra != $rb
        echo "RIGHT: DIVERGENCE. Substrate is in the frame sum."
    else
        echo "RIGHT: IDENTICAL"
    end
end

# === PUSH (both repos) ===
if test $DO_PUSH = 1
    echo ""
    echo "=== PUSH ==="
    git -C ~/bin/figure8 push 2>&1
    git -C ~/bin/thesis/PublicBuild push 2>&1
    echo "push OK (both)"
end
