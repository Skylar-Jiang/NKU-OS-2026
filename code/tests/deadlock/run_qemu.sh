#!/bin/bash
# Build a separate test kernel that runs one Challenge 1 scenario and boot it
# in QEMU. The working tree is never modified: the scenario call is injected
# into init_main of a temporary copy (the same idea as `make grade`).
#
#   tests/deadlock/run_qemu.sh <scenario> [monitor-commands]
#
#   scenario          : all | deadlock2 | deadlock3 | selflock | reentry | conflict | ...
#   monitor-commands  : optional, e.g. "help;kerninfo;lockinfo" typed at the K> prompt
#
# Output: tests/deadlock/results/<scenario>.txt
set -uo pipefail
cd "$(dirname "$0")/../.."
root=$PWD
case_name=${1:?usage: run_qemu.sh <scenario> [monitor-commands]}
commands=${2:-}
qemu=${QEMU:-qemu-system-riscv64}
limit=${TIMEOUT:-40}
results=$root/tests/deadlock/results
mkdir -p "$results"
log=$results/$case_name.txt

tmp=$(mktemp -d "${TMPDIR:-/tmp}/lab7-deadlock.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
cp -r "$root/." "$tmp/"
rm -rf "$tmp/bin" "$tmp/obj" "$tmp/tests/deadlock/results"

python3 - "$tmp" "$case_name" <<'PY'
import re, sys
from pathlib import Path
root, name = Path(sys.argv[1]), sys.argv[2]
proc = root / "kern/process/proc.c"
s = proc.read_text()
anchor = "size_t kernel_allocated_store = kallocated();"
assert s.count(anchor) == 1, "init_main anchor not found"
call = ('\n    extern void deadlock_test_run(const char *name);'
        '\n    deadlock_test_run("%s");' % name)
proc.write_text(s.replace(anchor, anchor + call))
# Member A's condition-variable philosophers may not be merged yet. Only in
# this temporary copy, fall back to the semaphore version so check_sync.c
# compiles; the note is printed so the log says so.
cs = root / "kern/sync/check_sync.c"
t = cs.read_text()
if not re.search(r"phi_take_forks_condvar\s*\([^;)]*\)\s*\{", t):
    t = t.replace("//lab7 function2 YOUR CODE",
        "//lab7 function2 YOUR CODE\n"
        "static void phi_take_forks_condvar(int i) { phi_take_forks_sema(i); }\n"
        "static void phi_put_forks_condvar(int i) { phi_put_forks_sema(i); }", 1)
    cs.write_text(t)
    print("NOTE: condvar philosophers missing, test copy uses semaphore stubs")
PY

if ! (cd "$tmp" && make -j4 >"$tmp/build.txt" 2>&1); then
    cat "$tmp/build.txt"
    echo "BUILD FAILED"
    exit 1
fi
grep -E "warning|error" "$tmp/build.txt" | grep -E "deadlock|critical_guard" || true

feed() {
    # give the kernel time to reach the monitor, then type each command
    sleep "${MONITOR_DELAY:-6}"
    IFS=';' read -ra cmds <<<"$commands"
    for c in "${cmds[@]}"; do
        printf '%s\r' "$c"
        sleep 1
    done
    sleep 2
}

if [ -n "$commands" ]; then
    feed | timeout "$limit" "$qemu" -machine virt -nographic -bios default \
        -device loader,file="$tmp/bin/ucore.img",addr=0x80200000 -no-reboot >"$log" 2>&1
else
    timeout "$limit" "$qemu" -machine virt -nographic -bios default \
        -device loader,file="$tmp/bin/ucore.img",addr=0x80200000 -no-reboot \
        </dev/null >"$log" 2>&1
fi
status=$?
echo "qemu exit status: $status (124 = stopped by host timeout)"
grep -a "LAB7-B" "$log" | grep -av "\[TEST\] T[0-9]* [a-z]" || true
