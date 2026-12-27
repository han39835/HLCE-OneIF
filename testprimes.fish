#!/usr/bin/env fish
set -l FIG8 ~/bin/figure8
cd $FIG8
set -e fish_glob

# --- Q36 ---
set -l N 36
set -l PRIME 151
set -l DIR "saves/q36_p151"
mkdir -p $DIR
echo "=== Q: 36th prime (151) ==="
cd throne && gcc -O2 -o throne throne.c && ./throne && cd ..
cp throne/throne.bin plate_data.bin
cp plate_data.bin $DIR/plate.bin

set -x FIG8_GPU 6600
set -x FIG8_RENDER_GPU 7600
set -x FIG8_MODE 1
taskset -c 1 glslangValidator -V -o left/left.comp.spv left/left.comp
taskset -c 1 gcc -O2 -o left/left left/left.c -lvulkan -lm
taskset -c 1 glslangValidator -V -o right/right.comp.spv right/right.comp
taskset -c 1 gcc -O2 -o right/right right/right.c -lvulkan -lm
rm -f cycle.txt cycle_prev.txt plate_hash.bin right_cycle.txt
rm -f $DIR/traj_left_6600.txt $DIR/traj_right_6600.txt
for i in (seq 1 36)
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

set -x FIG8_GPU 7600
set -x FIG8_RENDER_GPU 6600
taskset -c 1 glslangValidator -V -o left/left.comp.spv left/left.comp
taskset -c 1 gcc -O2 -o left/left left/left.c -lvulkan -lm
taskset -c 1 glslangValidator -V -o right/right.comp.spv right/right.comp
taskset -c 1 gcc -O2 -o right/right right/right.c -lvulkan -lm
rm -f cycle.txt cycle_prev.txt plate_hash.bin right_cycle.txt
rm -f $DIR/traj_left_7600.txt $DIR/traj_right_7600.txt
for i in (seq 1 36)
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

set -l la (xxd -p $DIR/final_left_6600.bin | tr -d '\n')
set -l lb (xxd -p $DIR/final_left_7600.bin | tr -d '\n')
set -l ra (xxd -p $DIR/final_right_6600.bin | tr -d '\n')
set -l rb (xxd -p $DIR/final_right_7600.bin | tr -d '\n')
printf 'LEFT  6600: %s\n' $la
printf 'LEFT  7600: %s\n' $lb
printf 'RIGHT 6600: %s\n' $ra
printf 'RIGHT 7600: %s\n' $rb
if test $la != $lb; echo "LEFT: DIVERGENCE"; else; echo "LEFT: IDENTICAL"; end
if test $ra != $rb; echo "RIGHT: DIVERGENCE"; else; echo "RIGHT: IDENTICAL"; end
echo ""

# --- Q37 ---
set -l N 37
set -l PRIME 157
set -l DIR "saves/q37_p157"
mkdir -p $DIR
echo "=== Q: 37th prime (157) ==="
cd throne && gcc -O2 -o throne throne.c && ./throne && cd ..
cp throne/throne.bin plate_data.bin
cp plate_data.bin $DIR/plate.bin

set -x FIG8_GPU 6600
set -x FIG8_RENDER_GPU 7600
set -x FIG8_MODE 1
taskset -c 1 glslangValidator -V -o left/left.comp.spv left/left.comp
taskset -c 1 gcc -O2 -o left/left left/left.c -lvulkan -lm
taskset -c 1 glslangValidator -V -o right/right.comp.spv right/right.comp
taskset -c 1 gcc -O2 -o right/right right/right.c -lvulkan -lm
rm -f cycle.txt cycle_prev.txt plate_hash.bin right_cycle.txt
rm -f $DIR/traj_left_6600.txt $DIR/traj_right_6600.txt
for i in (seq 1 37)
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

set -x FIG8_GPU 7600
set -x FIG8_RENDER_GPU 6600
taskset -c 1 glslangValidator -V -o left/left.comp.spv left/left.comp
taskset -c 1 gcc -O2 -o left/left left/left.c -lvulkan -lm
taskset -c 1 glslangValidator -V -o right/right.comp.spv right/right.comp
taskset -c 1 gcc -O2 -o right/right right/right.c -lvulkan -lm
rm -f cycle.txt cycle_prev.txt plate_hash.bin right_cycle.txt
rm -f $DIR/traj_left_7600.txt $DIR/traj_right_7600.txt
for i in (seq 1 37)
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

set -l la (xxd -p $DIR/final_left_6600.bin | tr -d '\n')
set -l lb (xxd -p $DIR/final_left_7600.bin | tr -d '\n')
set -l ra (xxd -p $DIR/final_right_6600.bin | tr -d '\n')
set -l rb (xxd -p $DIR/final_right_7600.bin | tr -d '\n')
printf 'LEFT  6600: %s\n' $la
printf 'LEFT  7600: %s\n' $lb
printf 'RIGHT 6600: %s\n' $ra
printf 'RIGHT 7600: %s\n' $rb
if test $la != $lb; echo "LEFT: DIVERGENCE"; else; echo "LEFT: IDENTICAL"; end
if test $ra != $rb; echo "RIGHT: DIVERGENCE"; else; echo "RIGHT: IDENTICAL"; end
echo ""

# --- Q38 ---
set -l N 38
set -l PRIME 163
set -l DIR "saves/q38_p163"
mkdir -p $DIR
echo "=== Q: 38th prime (163) ==="
cd throne && gcc -O2 -o throne throne.c && ./throne && cd ..
cp throne/throne.bin plate_data.bin
cp plate_data.bin $DIR/plate.bin

set -x FIG8_GPU 6600
set -x FIG8_RENDER_GPU 7600
set -x FIG8_MODE 1
taskset -c 1 glslangValidator -V -o left/left.comp.spv left/left.comp
taskset -c 1 gcc -O2 -o left/left left/left.c -lvulkan -lm
taskset -c 1 glslangValidator -V -o right/right.comp.spv right/right.comp
taskset -c 1 gcc -O2 -o right/right right/right.c -lvulkan -lm
rm -f cycle.txt cycle_prev.txt plate_hash.bin right_cycle.txt
rm -f $DIR/traj_left_6600.txt $DIR/traj_right_6600.txt
for i in (seq 1 38)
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

set -x FIG8_GPU 7600
set -x FIG8_RENDER_GPU 6600
taskset -c 1 glslangValidator -V -o left/left.comp.spv left/left.comp
taskset -c 1 gcc -O2 -o left/left left/left.c -lvulkan -lm
taskset -c 1 glslangValidator -V -o right/right.comp.spv right/right.comp
taskset -c 1 gcc -O2 -o right/right right/right.c -lvulkan -lm
rm -f cycle.txt cycle_prev.txt plate_hash.bin right_cycle.txt
rm -f $DIR/traj_left_7600.txt $DIR/traj_right_7600.txt
for i in (seq 1 38)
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

set -l la (xxd -p $DIR/final_left_6600.bin | tr -d '\n')
set -l lb (xxd -p $DIR/final_left_7600.bin | tr -d '\n')
set -l ra (xxd -p $DIR/final_right_6600.bin | tr -d '\n')
set -l rb (xxd -p $DIR/final_right_7600.bin | tr -d '\n')
printf 'LEFT  6600: %s\n' $la
printf 'LEFT  7600: %s\n' $lb
printf 'RIGHT 6600: %s\n' $ra
printf 'RIGHT 7600: %s\n' $rb
if test $la != $lb; echo "LEFT: DIVERGENCE"; else; echo "LEFT: IDENTICAL"; end
if test $ra != $rb; echo "RIGHT: DIVERGENCE"; else; echo "RIGHT: IDENTICAL"; end
echo ""

echo "=== ALL DATA ==="
for d in "saves/q36_p151" "saves/q37_p157" "saves/q38_p163"
    echo "--- $d/ ---"
    ls -la $d/ 2>/dev/null
    echo ""
end
