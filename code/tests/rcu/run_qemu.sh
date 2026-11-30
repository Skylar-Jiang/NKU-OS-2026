#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
root=$PWD
export PATH="/home/mcz/riscv/sifive-2020.12.8-verified/riscv64-unknown-elf-toolchain-10.2.0-2020.12.8-x86_64-linux-ubuntu14/bin:$PATH"
qemu=/home/mcz/riscv/qemu-4.1.1/bin/qemu-system-riscv64
mkdir -p tests/rcu/build tests/rcu/results
tmp=$(mktemp -d /tmp/lab7-c-rcu.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
# Lab7 shared migration is absent. Use the group's complete Lab6 thread
# kernel ONLY as a private test substrate; do not replace Lab7 starter files.
git -C .. archive origin/lab6 code | tar -xf - -C "$tmp"
cp kern/sync/{rcu.c,rcu.h,rcu_platform.h,rcu_test.c,rcu_test.h,sem.c,sem.h,wait.c,wait.h} "$tmp/code/kern/sync/"
python3 - "$tmp/code/kern/process/proc.c" <<'PY'
from pathlib import Path
import sys
p=Path(sys.argv[1]);s=p.read_text();at=s.index('init_main(void *arg)');at=s.index('{',at)+1
s=s[:at]+'\n    extern void rcu_test_run(void); rcu_test_run();\n'+s[at:];p.write_text(s)
PY
(cd "$tmp/code" && make -j4 SCHED=rr 'DEFS=-DWT_KSEM=0x00000100') > tests/rcu/results/qemu-build.txt 2>&1
if [ "${RCU_GDB:-0}" = 1 ]; then
 "$qemu" -machine virt -nographic -bios default -device loader,file="$tmp/code/bin/ucore.img",addr=0x80200000 -S -gdb tcp:127.0.0.1:12487 > tests/rcu/results/qemu.txt 2>&1 &
 pid=$!
 trap 'kill "$pid" 2>/dev/null || true; rm -rf "$tmp"' EXIT
 timeout 30 riscv64-unknown-elf-gdb -q -batch "$tmp/code/bin/kernel" -x tests/rcu/observe.gdb > tests/rcu/results/gdb.txt 2>&1
 wait "$pid"
else
 timeout 30 "$qemu" -machine virt -nographic -bios default -device loader,file="$tmp/code/bin/ucore.img",addr=0x80200000 > tests/rcu/results/qemu.txt 2>&1
fi
grep -q 'RCU KERNEL TEST PASS' tests/rcu/results/qemu.txt
grep -q 'init check memory pass.' tests/rcu/results/qemu.txt
grep 'RCU:' tests/rcu/results/qemu.txt
echo 'PASS: real RISC-V threads + official Lab7 sem/wait; private Lab6 substrate'
