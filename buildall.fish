#!/usr/bin/env fish
# ═══════════════════════════════════════════════════════════════════
# buildall.fish — ID
# ID
#
# MACHINE MAP (2027-01-01)
# ─────────────────────────────────────────────────────────────────
# THE WINDOW (PUBLIC)
#   ~/bin/thesis/PublicBuild/
#   → github.com/han39835/Hardware-level-consciousness-emulation
#
# THE MEAT (PRIVATE)
#   ~/bin/figure8/
#   → github.com/han39835/figure8 (private)
#
# THE BRAIN (NO GIT)
#   ~/bin/thesis/ (parent)
#   RULE: PublicBuild + push = PUBLIC. figure8 + push = PRIVATE.
#         thesis/ parent = NOTHING PUSHES.
#
# NEW ENTRIES (~/bin/)
#   wheels/       4.1 GB  rocm10.2 + rocm10.3/10.4a
#   models/       Qwen3VL GGUFs
#   trellis.cpp/  image-to-3D, GGML
#   BRAINS/       Phi4_9gb.cpp
#
# OUTSIDE ~/bin/
#   ~/.unsloth/studio/    12 GB  Unsloth, llama.cpp b13729, port 8888
#   ~/.cache/huggingface/ 16 GB  Qwen3-8B safetensors
#   ~/.cache/pip/         10 GB  wheel cache
#
# HARDWARE
#   CPU:  Ryzen 9 5900XT (Zen 3, SMT)
#   GPU0: RX 6600 XT (RDNA2, NAVI23)
#   GPU1: RX 7600 (RDNA3, NAVI33)
#   OS:   CachyOS / RADV
#
# ENV VARS
#   FIG8_FORCE=1    → left/ always recomputes (skip ping-pong)
#   FIG8_ENGINE=    → pin GPU by name ("6600" or "7600")
#   GGML_VULKAN_DEVICE=0|1  → pin llama.cpp GPU
#
# USAGE
#   fish buildall.fish              → compile + sync
#   fish buildall.fish --factorial  → compile + sync + run factorial
#   fish buildall.fish --run        → compile + sync + run figure8
# ═══════════════════════════════════════════════════════════════════

set -l FIG8 $HOME/bin/figure8
set -l PUBLIC $HOME/bin/thesis/PublicBuild
set -l THESIS $HOME/bin/thesis
set -l LLAMA $HOME/bin/llama.cpp

cd $FIG8

# ───────────────────────────────────────────────────────────────────
# 1. PATCHES (idempotent)
# ───────────────────────────────────────────────────────────────────

# right.c: malloc fix
if not grep -q "count \* sizeof(float)" right/right.c
    echo "patching right.c (malloc)..."
    sed -i 's/malloc(count)/malloc(count * sizeof(float))/' right/right.c
end

# right.c: math.h
if not grep -q "#include <math.h>" right/right.c
    echo "patching right.c (math.h)..."
    sed -i '/#include <vulkan\/vulkan.h>/a #include <math.h>' right/right.c
end

# right.c: 256-byte result buffer (was 4)
if not grep -q "mkbuf(dev, &mem, 256" right/right.c
    echo "patching right.c (256-byte buf)..."
    sed -i 's/mkbuf(dev, &mem, 4,/mkbuf(dev, &mem, 256,/' right/right.c
end

# right.c: isnan guard
if not grep -q "isnan(sum)" right/right.c
    echo "patching right.c (isnan guard)..."
    sed -i '/printf("RIGHT 4B: 0x%08x\\n", sum_bits);/i\
    if (isnan(sum) || isinf(sum)) { printf("ERROR: NaN/Inf — aborting\\n"); return 1; }' right/right.c
end
# right.c: overflow guard (fabsf)
if not grep -q "fabsf(sum) > 1e6f" right/right.c
    echo "patching right.c (overflow guard)..."
    sed -i '/isnan(sum) || isinf(sum)/a\    if (fabsf(sum) > 1e6f) { printf("ERROR: overflow (%.2e) — aborting\\n", (double)sum); return 1; }' right/right.c
end

# left.c: FIG8_FORCE guard
if not grep -q 'getenv("FIG8_FORCE")' left/left.c
    echo "patching left.c (FIG8_FORCE)..."
    sed -i 's/if (plate_hash == last_plate_hash \&\& prev_4b != 0)/if (!getenv("FIG8_FORCE") \&\& plate_hash == last_plate_hash \&\& prev_4b != 0)/' left/left.c
end

# proof8: env fix
if not grep -q "FIG8_GPU=" $HOME/bin/proof8 2>/dev/null
    echo "patching proof8..."
    sed -i 's/FIG8_GPU=/env FIG8_GPU=/' $HOME/bin/proof8 2>/dev/null
end

# ───────────────────────────────────────────────────────────────────
# 2. COMPILE
# ───────────────────────────────────────────────────────────────────

echo "compiling..."

# left
gcc -O2 -Wall -Wextra -o left/left left/left.c -lvulkan -lm

# right
gcc -O2 -Wall -Wextra -o right/right right/right.c -lvulkan -lm -lm

# camera
gcc -O2 -Wall -Wextra -o camera camera.c -lvulkan -lm

# figure8 (the live renderer — mouse-driven, ring, VLM)
gcc -O2 -Wall -Wextra -o figure8 figure8.c \
    -lvulkan -lglfw -lm -lpthread

# dino (older, with llama.cpp linked)
gcc -O2 -Wall -Wextra -o dino dino.c \
    -lvulkan -lglfw -lm -lpthread \
    -I$LLAMA/include \
    -I$LLAMA/ggml/include \
    $LLAMA/build/src/libllama.a \
    $LLAMA/build/ggml/src/libggml.a \
    $LLAMA/build/ggml/src/libggml-cpu.a \
    $LLAMA/build/ggml/src/ggml-vulkan/libggml-vulkan.a \
    $LLAMA/build/ggml/src/libggml-base.a \
    /usr/lib/libshaderc_combined.a \
    -lglslang -lSPIRV-Tools -lSPIRV-Tools-opt \
    -lstdc++ -lgomp -ldl -lz 2>/dev/null

# throne
gcc -O2 -Wall -Wextra -o throne/throne throne/throne.c -lm

# fma_bench
gcc -O2 -Wall -Wextra -o fma_bench probes/fma_bench.c -lvulkan -lm

# ───────────────────────────────────────────────────────────────────
# 3. SHADERS
# ───────────────────────────────────────────────────────────────────

echo "compiling shaders..."
for pair in "left/left.comp left/left.comp.spv" \
            "right/right.comp right/right.comp.spv" \
            "wave.comp wave.comp.spv" \
            "wave_funnel.comp wave_funnel.comp.spv" \
            "wave2.comp wave2.comp.spv" \
            "teardrop.comp teardrop.comp.spv" \
            "i8_funnel.comp i8_funnel.comp.spv"
    set -l src (string split " " $pair)[1]
    set -l dst (string split " " $pair)[2]
    if test -f $src
        glslc -O $src -o $dst 2>/dev/null
        if test $status -ne 0
            echo "  WARN: $src failed to compile"
        end
    end
end

# ───────────────────────────────────────────────────────────────────
# 4. SYNC → PublicBuild
# ───────────────────────────────────────────────────────────────────

echo "syncing → PublicBuild..."
cp figure8.c figure8 dino.c dino camera fma_bench $PUBLIC/ 2>/dev/null
cp wave.comp wave_funnel.comp $PUBLIC/ 2>/dev/null
cp right/right.c right/right $PUBLIC/right/ 2>/dev/null
cp left/left.c left/left $PUBLIC/left/ 2>/dev/null
cp throne/throne.c throne/throne $PUBLIC/throne/ 2>/dev/null
cp plate_data.bin cycle.txt right_cycle.txt loop.bin $PUBLIC/ 2>/dev/null
cp vlm_log.txt $PUBLIC/ 2>/dev/null
cp funnel/wave_funnel.comp $PUBLIC/ 2>/dev/null

if test -d exhibit
    if test -n (find exhibit -maxdepth 1 -name 'funnel_*.ppm' -print -quit 2>/dev/null)
        cp exhibit/funnel_*.ppm $PUBLIC/ 2>/dev/null
    end
    if test -n (find exhibit -maxdepth 1 -name 'wave_*.ppm' -print -quit 2>/dev/null)
        cp exhibit/wave_*.ppm $PUBLIC/ 2>/dev/null
    end
    set -l angles (find exhibit -maxdepth 1 -name 'angle_*.ppm' 2>/dev/null)
    if test (count $angles) -gt 0
        cp $angles $PUBLIC/ 2>/dev/null
    end
end

# ───────────────────────────────────────────────────────────────────
# 5. SYNC → thesis/
# ───────────────────────────────────────────────────────────────────

echo "syncing → thesis/"
cp -r $FIG8/*.c $FIG8/*.spv $THESIS/ 2>/dev/null

# ───────────────────────────────────────────────────────────────────
# 6. OPTIONAL: FACTORIAL
# ───────────────────────────────────────────────────────────────────

if test "$argv[1]" = "--factorial"
    echo ""
    echo "═══════════════════════════════════════════════════"
    echo "  FACTORIAL: 2 base × 2 engine × 4 components"
    echo "═══════════════════════════════════════════════════"
    echo ""

    set -l TS (date +%Y%m%d_%H%M%S)
    set -l RESULTS /tmp/factorial8_$TS.txt

    set -l GPU0 (vulkaninfo --summary 2>/dev/null | grep deviceName | sed -n '1p' | awk '{print $4}')
    set -l GPU1 (vulkaninfo --summary 2>/dev/null | grep deviceName | sed -n '2p' | awk '{print $4}')

    printf "factorial8  %s\n" (date) | tee -a $RESULTS
    printf "GPU0=%s  GPU1=%s\n" $GPU0 $GPU1 | tee -a $RESULTS
    printf "%-8s %-8s %-12s  %-12s  %-12s\n" "BASE" "ENGINE" "COMP" "LEFT 4B" "RIGHT 4B" | tee -a $RESULTS
    printf "────────────────────────────────────────────────────────────\n" | tee -a $RESULTS

    for base in 6600 7600
        for engine in 6600 7600

            # LEFT (forced recompute, silent)
            FIG8_FORCE=1 FIG8_ENGINE=$base taskset -c 1,13 ./left/left >/dev/null 2>&1
            set -l left_val (xxd -p cycle.txt 2>/dev/null)

            # RIGHT (silent)
            FIG8_ENGINE=$base taskset -c 1,13 ./right/right >/dev/null 2>&1
            set -l right_val (xxd -p right_cycle.txt 2>/dev/null)

            printf "%-8s %-8s %-12s  %-12s  %-12s\n" $base $engine "LEFT+RIGHT" $left_val $right_val | tee -a $RESULTS

            # CAMERA


            # GGUF
            set -l gguf_line ""
            GGML_VULKAN_DEVICE=$eng_idx taskset -c 1,13 \
                ~/bin/llama.cpp/build/bin/llama-cli \
                -m ~/bin/llama.cpp/models/archive/Qwen3-8B-Q6_K.gguf \
                -p "hello" -n 10 --temp 0 -no-cnv -t 2 2>&1 | \
                grep -o "eval time = [0-9.]*" | head -1 > /tmp/f8_gguf_ms.txt
            set gguf_line (cat /tmp/f8_gguf_ms.txt 2>/dev/null)
            printf "%-8s %-8s %-12s  %s ms\n" $base $engine "GGUF" $gguf_line | tee -a $RESULTS
            printf "\n" | tee -a $RESULTS
        end
    end

    printf "────────────────────────────────────────────────────────────\n" | tee -a $RESULTS
    printf "DONE: %s\n" $RESULTS | tee -a $RESULTS
    echo ""
end

# ───────────────────────────────────────────────────────────────────
# 7. OPTIONAL: RUN
# ───────────────────────────────────────────────────────────────────

if test "$argv[1]" = "--run"
    echo "launching figure8..."
    ./figure8
end

echo "buildall done."
