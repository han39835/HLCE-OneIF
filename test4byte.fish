#!/usr/bin/env fish
set -l FIG8 ~/bin/figure8
cd $FIG8
set -e fish_glob

for N in 38 37 36
    echo "=== GENERATE PLATE ==="
    cd throne && gcc -O2 -o throne throne.c && ./throne && cd ..
    cp throne/throne.bin plate_data.bin

    echo "=== TRAJECTORY 1: 7600 computes ($N cycles) ==="
    set -x FIG8_GPU 7600
    set -x FIG8_RENDER_GPU 6600
    rm -f cycle.txt
    rm -f traj_7600.txt
    for i in (seq 1 $N)
        taskset -c 1,13 ./left/left 2>/dev/null
        printf "%03d %s\n" $i (xxd -p cycle.txt | tr -d '\n') >> traj_7600.txt
    end

    echo "=== TRAJECTORY 2: 6600 computes ($N cycles) ==="
    set -x FIG8_GPU 6600
    set -x FIG8_RENDER_GPU 7600
    rm -f cycle.txt
    rm -f traj_6600.txt
    for i in (seq 1 $N)
        taskset -c 1,13 ./left/left 2>/dev/null
        printf "%03d %s\n" $i (xxd -p cycle.txt | tr -d '\n') >> traj_6600.txt
    end

    echo "=== COMPARE ($N) ==="
    set -l diffs (diff traj_7600.txt traj_6600.txt | grep -c '^<')
    echo "Total diffs at $N cycles: $diffs"
    printf '7600 last 5:\n'
    tail -5 traj_7600.txt
    printf '\n6600 last 5:\n'
    tail -5 traj_6600.txt

    if test $diffs -gt 0
        echo "=== DIVERGENCE FOUND AT $N CYCLES ==="
        diff traj_7600.txt traj_6600.txt
        break
    else
        echo "No divergence at $N. Trying $N-1..."
    end
end
