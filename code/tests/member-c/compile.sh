#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
export PATH="/home/mcz/riscv/sifive-2020.12.8-verified/riscv64-unknown-elf-toolchain-10.2.0-2020.12.8-x86_64-linux-ubuntu14/bin:$PATH"
mkdir -p tests/member-c/results
make -B obj/kern/process/proc.o > tests/member-c/results/compile.txt 2>&1
mkdir -p tests/member-c/build
echo '#include <pipe_design.h>' > tests/member-c/build/pipe-header.c
riscv64-unknown-elf-gcc -fsyntax-only -fno-builtin -Ilibs -Ikern/fs -Ikern/sync \
    tests/member-c/build/pipe-header.c >> tests/member-c/results/compile.txt 2>&1
echo 'PASS proc.o and Pipe design header compilation' >> tests/member-c/results/compile.txt
