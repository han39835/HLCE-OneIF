#!/usr/bin/env fish
# testprimes.fish — 36/37/38 prime questions, full data, both GPUs
set -l FIG8 ~/bin/figure8
cd $FIG8
set -e fish_glob

set -l MODEL exhibit/models/Qwen3VL-8B-Instruct-Q4_K_M.gguf
set -l MMPROJ exhibit/models/mmproj-Qwen3VL-8B-Instruct-F16.gguf
set -l LLM ~/bin/llama.cpp/build/bin/llama-cli

set -l QUESTIONS "36:151 37:157 38:163"

for q in $QUESTIONS
    set -l N (echo $q | cut -d: -f1)
    set -l PRIME (echo $q | cut -d: -f2)
    set -l DIR "saves/q"$N"_p"$PRIME

    echo "============================================"
    echo "  Q: What is the $Nth prime?  (expected: $PRIME)"
    echo "============================================"

    mkdir -p $DIR

    echo "=== GENERATE PLATE ==="
    cd throne && gcc -O2 -o throne throne.c && ./throne && cd ..
    cp throne/throne.bin plate_data.bin
    cp plate_data.bin $DIR/plate.bin

    # --- 6600: rebuild + run ---
    echo "=== 6600: $N cycles ==="
    set -x FIG8_GPU 6600
    set -x FIG8_RENDER_GPU 7600
    set -x FIG8_MODE 1
    taskset -c 1 glslangValidator -V -o left/left.comp.spv left/left.comp
    taskset -c 1 gcc -O2 -o left/left left/left.c -lvulkan -lm
    taskset -c 1 glslangValidator -V -o right/right.comp.spv right/right.comp
    taskset -c 1 gcc -O2 -o right/right right/right.c -lvulkan -lm

    rm -f cycle.txt cycle_prev.txt plate_hash.bin right_cycle.txt
    rm -f $DIR/traj_left_6600.txt $DIR/traj_right_6600.txt

    for i in (seq 1 $N)
        taskset -c 1,13 ./left/left 2>/dev/null
        printf "%03d %s\n" $i (xxd -p cycle.txt | tr -d '\n') >> $DIR/traj_left_6600.txt
        taskset -c 1,13 ./right/right 2>/dev/null
        printf "%03d %s\n" $i (xxd -p right_cycle.txt | tr -d '\n') >> $DIR/traj_right_6600.txt
    end
    cp loop.bin $DIR/loop_6600.bin 2>/dev/null
    cp cycle.txt $DIR/final_left_6600.bin
    cp right_cycle.txt $DIR/final_right_6600.bin
    printf '6600 LEFT:  '
    xxd -p $DIR/final_left_6600.bin | tr -d '\n'
    printf '\n'
    printf '6600 RIGHT: '
    xxd -p $DIR/final_right_6600.bin | tr -d '\n'
    printf '\n'

    # --- 7600: rebuild + run ---
    echo "=== 7600: $N cycles ==="
    set -x FIG8_GPU 7600
    set -x FIG8_RENDER_GPU 6600
    set -x FIG8_MODE 1
    taskset -c 1 glslangValidator -V -o left/left.comp.spv left/left.comp
    taskset -c 1 gcc -O2 -o left/left left/left.c -lvulkan -lm
    taskset -c 1 glslangValidator -V -o right/right.comp.spv right/right.comp
    taskset -c 1 gcc -O2 -o right/right right/right.c -lvulkan -lm

    rm -f cycle.txt cycle_prev.txt plate_hash.bin right_cycle.txt
    rm -f $DIR/traj_left_7600.txt $DIR/traj_right_7600.txt

    for i in (seq 1 $N)
        taskset -c 1,13 ./left/left 2>/dev/null
        printf "%03d %s\n" $i (xxd -p cycle.txt | tr -d '\n') >> $DIR/traj_left_7600.txt
        taskset -c 1,13 ./right/right 2>/dev/null
        printf "%03d %s\n" $i (xxd -p right_cycle.txt | tr -d '\n') >> $DIR/traj_right_7600.txt
    end
    cp loop.bin $DIR/loop_7600.bin 2>/dev/null
    cp cycle.txt $DIR/final_left_7600.bin
    cp right_cycle.txt $DIR/final_right_7600.bin
    printf '7600 LEFT:  '
    xxd -p $DIR/final_left_7600.bin | tr -d '\n'
    printf '\n'
    printf '7600 RIGHT: '
    xxd -p $DIR/final_right_7600.bin | tr -d '\n'
    printf '\n'

    # --- DELTA ---
    echo "=== DELTA ($Nth prime = $PRIME) ==="
    set -l la (xxd -p $DIR/final_left_6600.bin | tr -d '\n')
    set -l lb (xxd -p $DIR/final_left_7600.bin | tr -d '\n')
    set -l ra (xxd -p $DIR/final_right_6600.bin | tr -d '\n')
    set -l rb (xxd -p $DIR/final_right_7600.bin | tr -d '\n')
    printf 'LEFT  6600: %s\n' $la
    printf 'LEFT  7600: %s\n' $lb
    printf 'RIGHT 6600: %s\n' $ra
    printf 'RIGHT 7600: %s\n' $rb
    if test $la != $lb
        echo "LEFT: DIVERGENCE"
    else
        echo "LEFT: IDENTICAL"
    end
    if test $ra != $rb
        echo "RIGHT: DIVERGENCE"
    else
        echo "RIGHT: IDENTICAL"
    end
    set -l ldiffs (diff $DIR/traj_left_6600.txt $DIR/traj_left_7600.txt 2>/dev/null | grep -c '^<')
    set -l rdiffs (diff $DIR/traj_right_6600.txt $DIR/traj_right_7600.txt 2>/dev/null | grep -c '^<')
    echo "LEFT trajectory diffs: $ldiffs / $N"
    echo "RIGHT trajectory diffs: $rdiffs / $N"
    echo ""
end

echo "============================================"
echo "  ALL DATA:"
echo "============================================"
for d in "saves/q36_p151" "saves/q37_p157" "saves/q38_p163"
    echo "--- $d/ ---"
    ls -la $d/ 2>/dev/null
    echo ""
end
