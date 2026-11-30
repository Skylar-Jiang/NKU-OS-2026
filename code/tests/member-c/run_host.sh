#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
mkdir -p tests/member-c/build tests/member-c/results
python3 tests/member-c/generate.py
flags='-O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie'
inc='-Ilibs -Ikern/process -Ikern/trap -Ikern/mm -Ikern/fs -Ikern/sync -Ikern/debug -Itests/member-c -D__riscv_xlen=64 -fno-builtin'
gcc $flags $inc -c tests/member-c/host.c -o tests/member-c/build/test.o
gcc $flags $inc -c libs/string.c -o tests/member-c/build/string.o
gcc $flags -c tests/member-c/platform.c -o tests/member-c/build/platform.o
gcc $flags -no-pie tests/member-c/build/{test,string,platform}.o -o tests/member-c/build/test
tests/member-c/build/test | tee tests/member-c/results/host.txt
