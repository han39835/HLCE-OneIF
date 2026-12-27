#!/usr/bin/env fish
# PublicBuild.fish — figure8 build + run + test
# Lives in the same directory as the source. Works from clone or local.

set -l FIG8 (dirname (status -f))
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
set -l DIVERGE 0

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
        case --diverge
            set DIVERGE 1
        case --help
            echo "fish PublicBuild.fish [--gpu 7600|6600] [--flip] [--mode 0|1] [--test] [--build-only] [--push] [--primes] [--diverge]"
            echo ""
            echo "  --diverge    10-run divergence proof (6600 vs 7600)"
            echo "  --primes     36/37/38 prime test, full data"
            echo "  --test       run both configs, compare 4-byte delta"
            echo "  --build-only compile only"
            echo "  --push       push both repos"
            echo "  --gpu 6600   set BUILD+COMPUTE to 6600"
            echo "  --flip       swap COMPUTE and RENDER"
            echo "  --mode 0|1   0=max, 1=sum"
            exit 0
    end
end

# === PRE-FLIGHT (fail first, no work) ===
set -l errors 0

# Always required
set -l REQUIRED right/right.c right/right.comp throne/throne.c throne/plate_a.bin throne/plate_b.bin
for f in $REQUIRED
    if not test -f $f
        echo "MISSING: $f"
        set errors (math $errors + 1)
    end
end

# Full-build required (skip for --diverge)
if test $DIVERGE = 0
    set -l FULL left/left.c left/left.comp camera.c fma_bench.c wave.comp wave_funnel.comp
    for f in $FULL
        if not test -f $f
            echo "MISSING: $f"
            set errors (math $errors + 1)
        end
    end
    if not test -d exhibit/models/
        echo "MISSING: exhibit/models/"
        set errors (math $errors + 1)
    else
        set -l gguf (ls exhibit/models/*.gguf 2>/dev/null)
        if test -z "$gguf"
            echo "MISSING: exhibit/models/*.gguf"
            set errors (math $errors + 1)
        end
    end
end

# Stale check: binary older than source
if test -f right/right.c -a -f right/right
    if test (stat -c %Y right/right.c) -gt (stat -c %Y right/right)
        echo "STALE: right/right (recompile needed)"
        set errors (math $errors + 1)
    end
end
if test -f left/left.c -a -f left/left
    if test (stat -c %Y left/left.c) -gt (stat -c %Y left/left)
        echo "STALE: left/left (recompile needed)"
        set errors (math $errors + 1)
    end
end

# Tools
set -l TOOLS glslangValidator gcc taskset xxd
if test $DIVERGE = 0
    set TOOLS $TOOLS ffmpeg python3
end
for t in $TOOLS
    if not command -q $t
        echo "MISSING: $t (not in PATH)"
        set errors (math $errors + 1)
    end
end

if test $errors -gt 0
    echo ""
    echo "PRE-FLIGHT FAILED: $errors error(s). No work done."
    exit 1
end
echo "pre-flight OK"

# === COMPILE ===
echo "=== COMPILE ==="
taskset -c 1 glslangValidator -V -o right/right.comp.spv right/right.comp; or begin; echo "right.comp FAIL"; exit 1; end
taskset -c 1 gcc -O2 -o right/right right/right.c -lvulkan -lm; or begin; echo "right FAIL"; exit 1; end

if test $DIVERGE = 0
    taskset -c 1 glslangValidator -V -o wave.comp.spv wave.comp; or begin; echo "wave.comp FAIL"; exit 1; end
    taskset -c 1 glslangValidator -V -o wave_funnel.comp.spv wave_funnel.comp; or begin; echo "wave_funnel FAIL"; exit 1; end
    taskset -c 1 glslangValidator -V -o left/left.comp.spv left/left.comp; or begin; echo "left FAIL"; exit 1; end
    taskset -c 1 gcc -O2 -o left/left left/left.c -lvulkan -lm; or begin; echo "left FAIL"; exit 1; end
    taskset -c 1 gcc -O2 -o camera camera.c -lvulkan -lm; or begin; echo "camera FAIL"; exit 1; end
    taskset -c 1 gcc -O2 -o fma_bench fma_bench.c -lpthread -lm; or begin; echo "fma_bench FAIL"; exit 1; end
end
echo "compile OK"

# === THRONE ===
echo "=== THRONE ==="
cd throne && gcc -O2 -o throne throne.c && ./throne && cd ..
cp throne/throne.bin plate_data.bin
echo "throne OK"

# === DIVERGE: 10-run proof, stop ===
if test $DIVERGE = 1
    echo "=== DIVERGENCE PROOF (10 runs) ==="
    set -l diverge_count 0
    for i in (seq 1 10)
        set -x FIG8_GPU 6600
        rm -f right_cycle.txt
        taskset -c 1,13 ./right/right 2>/dev/null
        set -l a (xxd -p right_cycle.txt | tr -d '\n')
        set -x FIG8_GPU 7600
        rm -f right_cycle.txt
        taskset -c 1,13 ./right/right 2>/dev/null
        set -l b (xxd -p right_cycle.txt | tr -d '\n')
        if test $a = $b
            echo "RUN $i: IDENTICAL ($a)"
        else
            echo "RUN $i: DIVERGENCE ($a vs $b)"
            set diverge_count (math $diverge_count + 1)
        end
    end
    echo ""
    echo "RESULT: $diverge_count/10 DIVERGENCE"
    if test $diverge_count -eq 10
        echo "SUBSTRATE CONFIRMED"
    end
    if test $DO_PUSH = 1
        git push 2>&1
    end
    exit 0
end

# === BUILD-ONLY ===
if test $BUILD_ONLY = 1
    echo "build-only: done."
    if test $DO_PUSH = 1
        git push 2>&1
    end
    exit 0
end

# === PRIMES: run test, stop ===
if test $PRIMES = 1
    echo "=== PRIMES TEST (36/37/38) ==="
    fish testprimes.fish
    if test $DO_PUSH = 1
        git push 2>&1
    end
    exit 0
end

# === FULL BUILD ===
set -x FIG8_GPU $COMPUTE
set -x FIG8_RENDER_GPU $RENDER
set -x FIG8_MODE $MODE

echo "============================================"
echo "  BUILD:   $BUILD"
echo "  COMPUTE: $COMPUTE"
echo "  RENDER:  $RENDER"
echo "  MODE:    $MODE (0=max, 1=sum)"
echo "============================================"

# INTEL FLAG
if test -f "intel.flag"
    echo "Intel mode: 36->72"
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
print(f'  intel: {len(doubled)} floats = 72 plates')
"
    cp throne/throne_intel.bin plate_data.bin
end

# COLLAPSE
echo "=== COLLAPSE ($COMPUTE) ==="
taskset -c 1,13 ./left/left 2>&1
cp cycle.txt cycle_$COMPUTE.txt 2>/dev/null
printf '%s hex: ' $COMPUTE
xxd -p cycle_$COMPUTE.txt | tr -d '\n'
printf '\n'
echo "collapse OK"

# SAVE
mkdir -p saves/$COMPUTE
cp cycle.txt saves/$COMPUTE/cycle.txt 2>/dev/null
cp loop.bin saves/$COMPUTE/loop.bin 2>/dev/null

# RENDER 2D
echo "=== RENDER 2D ($RENDER) ==="
taskset -c 1,13 ./camera 2>&1
ffmpeg -y -framerate 10 -i wave_%04d.ppm -c:v libx264 -pix_fmt yuv420p exhibit/wave_tiles.mkv 2>/dev/null
echo "2D OK"

# RIGHT
echo "=== RIGHT ($COMPUTE) ==="
taskset -c 1,13 ./right/right 2>&1
cp right_cycle.txt right_$COMPUTE.txt 2>/dev/null
printf '%s right 4B: ' $COMPUTE
xxd -p right_$COMPUTE.txt | tr -d '\n'
printf '\n'
echo "right OK"

# RENDER SPHERE
echo "=== RENDER SPHERE ($RENDER) ==="
taskset -c 1,13 ./camera --mode funnel --az 0.785 --el 0.0 2>&1
ffmpeg -y -framerate 10 -i funnel_%04d.ppm -c:v libx264 -pix_fmt yuv420p exhibit/wave_funnel.mp4 2>/dev/null
rm -f funnel_*.ppm 2>/dev/null
echo "sphere OK"

# RENDER HALLWAY
echo "=== RENDER HALLWAY ($RENDER) ==="
taskset -c 1,13 ./camera --mode funnel --el 0.5 2>&1
ffmpeg -y -framerate 10 -i funnel_%04d.ppm -c:v libx264 -pix_fmt yuv420p exhibit/wave_sphere.mp4 2>/dev/null
rm -f funnel_*.ppm 2>/dev/null
echo "hallway OK"

# VLM PANEL
echo "=== VLM PANEL ($RENDER) ==="
./camera --single --mode funnel --az 0.0 --el 0.0 --out angle_a.ppm 2>/dev/null
./camera --single --mode funnel --az 1.0 --el 0.0 --out angle_b.ppm 2>/dev/null
./camera --single --mode funnel --az 2.0 --el 0.0 --out angle_c.ppm 2>/dev/null
ffmpeg -y -i angle_a.ppm -i angle_b.ppm -i angle_c.ppm -filter_complex "[0:v]scale=1920:-1[a];[1:v]scale=1920:-1[b];[2:v]scale=1920:-1[c];[a][b][c]vstack=inputs=3" -update 1 exhibit/vlm_3page.png 2>/dev/null
rm -f angle_*.ppm 2>/dev/null
echo "panel OK"

# GUI
echo "=== GUI ==="
python3 exhibit/gui.py

# TEST MODE
if test $TEST = 1
    echo ""
    echo "=== TEST: flipped ==="
    set -x FIG8_GPU $RENDER
    set -x FIG8_RENDER_GPU $COMPUTE
    rm -f cycle.txt
    taskset -c 1,13 ./left/left 2>&1
    cp cycle.txt cycle_$RENDER.txt 2>/dev/null
    taskset -c 1,13 ./right/right 2>&1
    cp right_cycle.txt right_$RENDER.txt 2>/dev/null

    set -l a (xxd -p cycle_$COMPUTE.txt | tr -d '\n')
    set -l b (xxd -p cycle_$RENDER.txt | tr -d '\n')
    printf '%s left:  %s\n' $COMPUTE $a
    printf '%s left:  %s\n' $RENDER $b
    if test $a != $b; echo "LEFT: DIVERGENCE"; else; echo "LEFT: IDENTICAL"; end

    set -l ra (xxd -p right_$COMPUTE.txt | tr -d '\n')
    set -l rb (xxd -p right_$RENDER.txt | tr -d '\n')
    printf '%s right: %s\n' $COMPUTE $ra
    printf '%s right: %s\n' $RENDER $rb
    if test $ra != $rb; echo "RIGHT: DIVERGENCE"; else; echo "RIGHT: IDENTICAL"; end
end

# PUSH
if test $DO_PUSH = 1
    echo "=== PUSH ==="
    git -C ~/bin/figure8 push 2>&1
    git -C ~/bin/thesis/PublicBuild push 2>&1
    echo "push OK"
end
