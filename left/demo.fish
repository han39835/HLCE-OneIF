# ~/bin/figure8/demo.fish
# Run this. It shows the figure-8 "loop" and lets you type prompts.

echo "=== FIGURE-8 LOOP (Ctrl+C to stop) ==="
echo "Type a prompt below. The 4-byte state will jump."
echo ""

while true;
    # capture current state every tick
    if test -f cycle.txt; and test -s cycle.txt
        echo (xxd -p cycle.txt | string trim) >> trail.txt
    end

    # Wait for user input (this is the "figure-8 tick")
       printf "  prompt: "
    set prompt (read)
    if test -z $prompt; continue; end

    # ... run plate, get new 4 bytes ...
end



    # THE INTERRUPTION: run the plate pipeline
    echo "  running plate..."
    taskset -c 1,13 ~/bin/llama.cpp/build/bin/llama-cli \
        -m ~/bin/llama.cpp/models/qwen3/Qwen3-8B-Q4_K_M.gguf \
        -p "$prompt" -n 1 --temp 0 -t 2 \
        --split-mode layer --tensor-split 2,1 </dev/null 2>/dev/null

    ./left 2>&1 | grep "4B:"

    # Show the new state (the JUMP)
    set new (xxd -p cycle.txt | string trim)
    echo "  JUMP: 0x$prev → 0x$new"
    echo ""
end
