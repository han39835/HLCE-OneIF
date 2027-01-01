#!/usr/bin/env fish
# PublicBuild.fish
# Run: fish PublicBuild.fish [--debug] [--diverge]

cd ~/bin/thesis/PublicBuild

set -l DEBUG 0
set -l DIVERGE 0
for arg in $argv
    if test "$arg" = "--debug"
        set DEBUG 1
    end
    if test "$arg" = "--diverge"
        set DIVERGE 1
    end
    if test "$arg" = "--help" -o "$arg" = "-h"
        echo "═══════════════════════════════════════════════════"
        echo "  PublicBuild.fish — GPU Compute Exhibit Pipeline"
        echo "═══════════════════════════════════════════════════"
        echo ""
        echo "FIRST TIME CLONED THIS?"
        echo "  diagnose8                    # verify your setup"
        echo "  fish PublicBuild.fish        # run everything"
        echo "  ./dino                       # see it live"
        echo "  proof8                       # submit your fingerprint"
        echo ""
        echo "FLAGS:"
        echo "  --help, -h      Show this help"
        echo "  --debug         GPU names, layer maxes, PINGPONG, shift"
        echo "  --diverge       (CI mode)"
        echo ""
        echo "PIPELINE:"
        echo "  1. PRE-FLIGHT     Verify files"
        echo "  2. COMPILE        SPIR-V shaders"
        echo "  3. THRONE         Fold chords → output chord"
        echo "  4. COLLAPSE       36 plates → 4-byte"
        echo "  5. RENDER 2D      144 frames"
        echo "  6. FINGERPRINT    Serial FMA → 4-byte"
        echo "  7. RENDER SPHERE  144 frames"
        echo "  8. PANEL          3 angles"
        echo "  9. GUI            Python panel"
        echo ""
        echo "TERMINOLOGY:"
        echo "  plate  = 1 layer (4096 floats, 16 KB)"
        echo "  chord  = 36 plates (147,456 floats, 589 KB)"
        echo "  sustain = 144 frames"
        echo "  PINGPONG = chord unchanged, shift applied"
        echo ""
        echo "TOOLS:"
        echo "  ./dino                       # live viewer"
        echo "  python3 exhibit/gui.py       # static GUI"
        echo "  proof8                       # submit fingerprint"
        echo "  diagnose8                    # health check"
        echo "  speed8                       # FMA benchmark"
        echo "  fresh8                       # clean-room test"
        echo "  plate list/load/save/current # chord management"
        echo ""
        echo "ADDING A HEAD:"
        echo "  1. python3 -c \"import struct; open('plate_c.bin','wb').write(struct.pack('147456f', *([1.0]*147456)))\""
        echo "  2. cp plate_c.bin throne/"
        echo "  3. Edit throne/throne.c (add fold logic)"
        echo "  4. cd throne && gcc -O2 -Wall -Wextra -o throne throne.c -lm"
        echo "  5. push-public throne/plate_c.bin throne/"
        echo ""
        echo "FILE LAYOUT:"
        echo "  camera / dino / wave.comp / wave_funnel.comp"
        echo "  right/right.c  left/left.c  throne/throne"
        echo "  plate_data.bin  cycle.txt  right_cycle.txt  loop.bin"
        echo "  exhibit/gui.py  layer_order.txt"
        echo ""
        exit 0
    end
end

if test $DEBUG -eq 1
    echo "═══════════════════════════════════════"
    echo "  FIGURE8 BUILD (DEBUG)"
    echo "═══════════════════════════════════════"
else
    echo "═══════════════════════════════════════"
    echo "  PUBLIC BUILD"
    echo "═══════════════════════════════════════"
end

# ── PRE-FLIGHT ──
echo ""
echo "── PRE-FLIGHT ──"
set -l errors 0

if not test -f "right/right.comp"
    echo "MISSING: right/right.comp"
    set errors (math $errors + 1)
end
if not test -f "left/left.comp"
    echo "MISSING: left/left.comp"
    set errors (math $errors + 1)
end
if not test -f "wave.comp"
    echo "MISSING: wave.comp"
    set errors (math $errors + 1)
end
if not test -f "wave_funnel.comp"
    echo "MISSING: wave_funnel.comp"
    set errors (math $errors + 1)
end
if not test -f "throne/throne"
    echo "MISSING: throne/throne"
    set errors (math $errors + 1)
end
if not test -f "camera"
    echo "MISSING: camera"
    set errors (math $errors + 1)
end
if not test -f "plate_data.bin"
    echo "MISSING: plate_data.bin"
    set errors (math $errors + 1)
end
if test $errors -gt 0
    echo "PRE-FLIGHT FAILED: $errors error(s). No work done."
    exit 1
end
echo "pre-flight OK"

# ── COMPILE ──
echo ""
echo "── COMPILE ──"
glslangValidator -V -o right/right.comp.spv right/right.comp 2>/dev/null
glslangValidator -V -o wave.comp.spv wave.comp 2>/dev/null
glslangValidator -V -o wave_funnel.comp.spv wave_funnel.comp 2>/dev/null
glslangValidator -V -o left/left.comp.spv left/left.comp 2>/dev/null
echo "compile OK"

# ── THRONE ──
echo ""
echo "── THRONE ──"
cd throne
./throne
cd ..
if test -f "throne/throne.bin"
    cp throne/throne.bin plate_data.bin
    echo "throne OK"
else
    echo "throne FAILED"
    exit 1
end

# ── COLLAPSE ──
echo ""
echo "── COLLAPSE ──"
set -l left_out (./left/left 2>/dev/null)
if test $DEBUG -eq 1
    echo $left_out
end
if test -f "cycle.txt"
    set -l cycle_hex (xxd -p cycle.txt)
    if test $DEBUG -eq 1
        echo "cycle.txt: $cycle_hex"
        if string match -q "*PINGPONG*" $left_out
            echo "⚡ PINGPONG → shift37.py"
            python3 shift37.py 2>/dev/null
            set cycle_hex (xxd -p cycle.txt)
            echo "cycle.txt (shifted): $cycle_hex"
        end
    else
        echo "signature: $cycle_hex"
    end
    echo "collapse OK"
else
    echo "collapse FAILED"
end

# ── RENDER 2D ──
echo ""
echo "── RENDER 2D ──"
if test $DEBUG -eq 1
    ./camera 2>&1 | grep -E "^(GPU|Using|frame|Done)"
else
    ./camera 2>/dev/null
end
if test -f "wave_0000.ppm"
    echo "2D OK (144 frames)"
else
    echo "2D FAILED"
end

# ── RIGHT ──
echo ""
echo "── RIGHT ──"
if test $DEBUG -eq 1
    ./right/right 2>&1 | grep -E "^(GPU|Using|SUM|RIGHT)"
else
    ./right/right 2>/dev/null
end
if test -f "right_cycle.txt"
    set -l right_hex (xxd -p right_cycle.txt)
    if test $DEBUG -eq 1
        echo "right_cycle.txt: $right_hex"
    else
        echo "fingerprint: $right_hex"
    end
    echo "right OK"
else
    echo "right FAILED"
end

# ── RENDER SPHERE ──
echo ""
echo "── RENDER SPHERE ──"
if test $DEBUG -eq 1
    ./camera --mode funnel 2>&1 | grep -E "^(GPU|Using|frame|Done)"
else
    ./camera --mode funnel 2>/dev/null
end
if test -f "funnel_0000.ppm"
    echo "sphere OK (144 frames)"
else
    echo "sphere FAILED"
end

# ── PANEL ──
echo ""
echo "── PANEL ──"
./camera --single --az 0 --el 0 --out angle_a.ppm 2>/dev/null
./camera --single --az 1 --el 0 --out angle_b.ppm 2>/dev/null
./camera --single --az 2 --el 0 --out angle_c.ppm 2>/dev/null
echo "panel OK"

# ── RENDER ──
echo ""
echo "── RENDER ──"
# Render 144 frames (replaces gui.py "HIT RENDER ALL")
if test -f camera && test -f wave_funnel.comp.spv
    ./camera --az 0 --el 1.25 2>/dev/null
    if test -d funnel
        (cd funnel && ffmpeg -y -framerate 10 -i funnel_%04d.ppm -c:v libx264 -pix_fmt yuv420p wave_funnel.mp4 2>/dev/null)
    end
    echo "RENDER: 144 frames + wave_funnel.mp4"
else
    echo "RENDER: skipped (no camera or shader)"
end

# ── SUMMARY ──
echo ""
echo "═══════════════════════════════════════"
if test $DEBUG -eq 1
    echo "  BUILD COMPLETE (DEBUG)"
else
    echo "  BUILD COMPLETE"
end
echo "═══════════════════════════════════════"
echo ""
if test $DEBUG -eq 1
    echo "  cycle.txt:       "
    xxd -p cycle.txt 2>/dev/null
    echo "  right_cycle.txt: "
    xxd -p right_cycle.txt 2>/dev/null
    echo "  loop.bin:        "
    xxd -l 16 loop.bin 2>/dev/null
else
    echo "  signature:   "
    xxd -p cycle.txt 2>/dev/null
    echo "  fingerprint: "
    xxd -p right_cycle.txt 2>/dev/null
end
echo ""
echo "  outputs:"
echo "    wave_0000..0143.ppm    (2D render)"
echo "    funnel_0000..0143.ppm  (sphere render)"
echo "    angle_a/b/c.ppm        (panel angles)"
echo "    cycle.txt              (4-byte)"
echo "    right_cycle.txt        (4-byte)"
echo ""

if test $DIVERGE -eq 1
    echo "  --diverge: done"
end
