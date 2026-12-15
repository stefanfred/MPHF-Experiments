#!/usr/bin/env bash
# Benchmark of the (k, alpha) settings of the PHF evaluation chapter. Construction times above
# MAXNS nanoseconds per key are cut off by the watchdog of Contender (TOOSLOW line, exit code 75); the run resumes
# with the next configuration.
#
#   scripts/phfeval.sh smoke  N OUT.log                 # all configurations, finds the ones below the limit
#   scripts/phfeval.sh full   N OUT.log ALLOWED.txt     # only the allowed configurations (name|k|loadFactor)
#   scripts/phfeval.sh allowed OUT.log ALLOWED.txt      # extracts the allowed list from a smoke log
set -uo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
bin="${BIN:-$here/build/Comparison}"
MAXNS="${MAXNS:-10000}"
Q="${Q:-50000000}"
EXCLUDE="${EXCLUDE:-}"   # comma separated contender flags that are skipped
# (k, alpha) settings: k=1, k=16 and k=256
SETTINGS=("1 1,0.8" "16 1,0.8,0.6" "256 1,0.95,0.9")

mode="$1"; shift
if [ "$mode" = allowed ]; then
    python3 - "$1" "$2" <<'P'
import re, sys
out = set()
for line in open(sys.argv[1], errors="replace"):
    m = re.match(r"^RESULT name=(.*?) bitsPerElement=(.*)$", line.rstrip("\n"))
    if not m: continue
    f = dict(kv.split("=", 1) for kv in ("bitsPerElement=" + m.group(2)).split())
    ns = float(f["constructionTimeMilliseconds"]) * 1e6 / float(f["N"])
    if ns < 10000:
        out.add(f"{m.group(1)}|{f['k']}|{float(f['loadFactor']):.6g}")
open(sys.argv[2], "w").write("\n".join(sorted(out)) + "\n")
print(len(out), "configurations below the limit")
P
    exit 0
fi

N="$1"; log="$2"; allowed="${3:-}"
: > "$log"
for s in "${SETTINGS[@]}"; do
    set -- $s; k=$1; alphas=$2
    start=0
    while true; do
        extra=()
        [ -n "$allowed" ] && extra=(--configList "$allowed")
        tmp="$log.cur"
        stdbuf -oL -eL "$bin" --all -n "$N" -q "$Q" -k "$k" -l "$alphas" --maxConstructionNsPerKey "$MAXNS" ${EXCLUDE:+--exclude "$EXCLUDE"} \
               --startConfig "$start" "${extra[@]}" > "$tmp" 2>&1
        rc=$?
        cat "$tmp" >> "$log"
        if [ $rc -eq 75 ]; then
            idx=$(grep -o 'TOOSLOW index=[0-9]*' "$tmp" | tail -1 | cut -d= -f2)
            echo "[phfeval] k=$k: config $idx too slow, resuming at $((idx+1))" | tee -a "$log"
            start=$((idx+1))
            rm -f "$tmp"
        elif [ $rc -ne 0 ]; then
            idx=$(grep -o 'CONFIGSTART index=[0-9]*' "$tmp" | tail -1 | cut -d= -f2)
            echo "[phfeval] k=$k: CRASH (exit $rc) in config $idx $(grep -a 'CONFIGSTART index='$idx' ' "$tmp" | head -1), resuming at $((idx+1))" | tee -a "$log"
            start=$((idx+1))
            rm -f "$tmp"
        else
            rm -f "$tmp"; break
        fi
    done
done
echo "[phfeval] done" | tee -a "$log"
