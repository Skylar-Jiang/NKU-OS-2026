#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
mkdir -p tests/rcu/build tests/rcu/results
flags='-O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie'
inc='-Ilibs -Ikern/sync -Ikern/debug -Itests/rcu -D__riscv_xlen=64 -DRCU_HOST_TEST -fno-builtin'
gcc $flags $inc -c kern/sync/rcu.c -o tests/rcu/build/rcu.o
gcc $flags $inc -c tests/rcu/host.c -o tests/rcu/build/test.o
gcc $flags -c tests/rcu/platform.c -o tests/rcu/build/platform.o
gcc $flags -no-pie -pthread tests/rcu/build/{rcu,test,platform}.o -o tests/rcu/build/test
timeout 20 tests/rcu/build/test | tee tests/rcu/results/host.txt
