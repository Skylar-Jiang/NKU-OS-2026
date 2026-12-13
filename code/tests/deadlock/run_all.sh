#!/bin/bash
# Run the Challenge 1 suite and every fatal scenario, then check the logs.
# A fatal scenario passes only if its log contains the expected report type,
# its specific diagnostic line, the monitor banner and real answers to the
# commands typed at the K> prompt (a host timeout alone proves nothing).
set -uo pipefail
cd "$(dirname "$0")"
summary=results/summary.txt
mkdir -p results
: >"$summary"
fail=0

check() { # name, file, pattern...
    local name=$1 file=$2; shift 2
    local p
    for p in "$@"; do
        if ! grep -aqF -- "$p" "$file"; then
            echo "FAIL $name: missing '$p'" | tee -a "$summary"
            fail=1
            return
        fi
    done
    echo "PASS $name" | tee -a "$summary"
}

TIMEOUT=60 ./run_qemu.sh all >/dev/null
check "suite T01-T17" results/all.txt "[LAB7-B][TEST] ALL PASS" "init check memory pass."

monitor=("Welcome to the kernel debug monitor!!" "K> help" "kerninfo - Display information about the kernel."
         "Kernel executable memory footprint" "tracked mutexes:" "[LAB7-B][MONITOR] entering kernel monitor")
run() { # scenario, expected lines...
    local name=$1; shift
    TIMEOUT=25 ./run_qemu.sh "$name" "help;kerninfo;lockinfo" >/dev/null
    check "$name" "results/$name.txt" "$@" "${monitor[@]}"
}
run deadlock2 "type      : DEADLOCK" "wait-for cycle (2 threads)" "circular-wait=yes"
run deadlock3 "type      : DEADLOCK" "wait-for cycle (3 threads)" "circular-wait=yes"
run selflock  "type      : SELF-DEADLOCK" "thread waits for a mutex it already holds"
run reentry   "type      : REENTRY" "is already inside"
run conflict  "type      : CRITICAL-CONFLICT" "intruder  :" "mutual exclusion of the section is broken"
run badunlock "type      : BAD-UNLOCK" "double unlock"

echo "result: $([ $fail = 0 ] && echo ALL PASS || echo FAILED)" | tee -a "$summary"
exit $fail
