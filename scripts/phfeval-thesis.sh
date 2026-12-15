#!/bin/bash -l
#SBATCH --job-name=phf-thesis
#SBATCH --partition=feigenbaum
#SBATCH --exclusive
#SBATCH --time=72:00:00
#SBATCH --output=/nfs/work/hermann/phfeval/logs/thesis-%j.out
# Large benchmark of the PHF evaluation chapter: every contender of the registry for (k, alpha) in
# {1: 1, 0.8; 16: 1, 0.8, 0.6; 256: 1, 0.95, 0.9} (see phfeval.sh), without ShockHash (incl. bipartite and flat),
# the previous MorphisHash versions, the old threshold-based bumping, GPU PHOBIC, k-RecSplit and PaCHash.
# 1. Smoke run at 1e6 keys finds the configurations below 10 us/key construction time (so that the full run is not
#    cut by the watchdog and does not start with a stale list). Set SKIP_SMOKE=1 to reuse allowed-thesis.txt.
# 2. Full run at 1e7 keys with these configurations only.
# Submit with sbatch (never salloc): sbatch scripts/phfeval-thesis.sh
set -euo pipefail
W=/nfs/work/hermann/phfeval
cd $W/MPHF-Experiments
cmake --build build -j16 --target Comparison 2>&1 | tail -3
export EXCLUDE=shockhash,bipartiteShockHash,bipartiteShockHashFlat,morphisHash,morphisHashFlat,thresholdBasedOld,gpuPhobic,kRecSplit,pachash
export MAXNS=10000
if [ -z "${SKIP_SMOKE:-}" ]; then
    NO_COOLDOWN=1 Q=1000000 scripts/phfeval.sh smoke 1000000 $W/logs/thesis-smoke.log
    scripts/phfeval.sh allowed $W/logs/thesis-smoke.log $W/allowed-thesis.txt
fi
Q=20000000 scripts/phfeval.sh full 10000000 $W/logs/thesis.log $W/allowed-thesis.txt
