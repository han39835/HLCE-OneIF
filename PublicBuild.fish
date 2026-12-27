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
set -l REQUIRED right/right.c right/r
