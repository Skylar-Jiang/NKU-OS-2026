#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
python3 tests/sync-a/generate.py
gcc -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -Wno-sign-compare -fsanitize=undefined -pthread tests/sync-a/host.c -o tests/sync-a/build/test
timeout 35 tests/sync-a/build/test
