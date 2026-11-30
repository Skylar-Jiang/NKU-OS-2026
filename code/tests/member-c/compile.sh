#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
export PATH="/home/mcz/riscv/sifive-2020.12.8-verified/riscv64-unknown-elf-toolchain-10.2.0-2020.12.8-x86_64-linux-ubuntu14/bin:$PATH"
mkdir -p tests/member-c/results
make obj/kern/process/proc.o > tests/member-c/results/compile.txt 2>&1
