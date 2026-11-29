#!/bin/bash
# Reuse installed tools; explicit caller settings take precedence.
export GCCPREFIX="${GCCPREFIX:-riscv64-unknown-elf-}"
if ! command -v "${GCCPREFIX}gcc" >/dev/null 2>&1; then
    for bin in "$HOME/riscv-elf-toolchains/bin" "$HOME"/riscv/*/bin \
               "$HOME"/riscv/*/*/bin /opt/riscv/bin; do
        if [ -x "$bin/${GCCPREFIX}gcc" ]; then
            export PATH="$bin:$PATH"
            break
        fi
    done
fi
if ! command -v "${GCCPREFIX}gcc" >/dev/null 2>&1; then
    echo "Set PATH or GCCPREFIX to an installed RISC-V toolchain." >&2
    return 1 2>/dev/null || exit 1
fi
if [ -z "${QEMU:-}" ]; then
    for qemu in qemu-system-riscv64 "$HOME"/riscv/qemu-*/bin/qemu-system-riscv64 \
                /usr/local/bin/qemu-system-riscv64 /opt/qemu/bin/qemu-system-riscv64; do
        if command -v "$qemu" >/dev/null 2>&1; then
            QEMU=$(command -v "$qemu")
            break
        fi
    done
fi
if [ -z "${QEMU:-}" ] || ! command -v "$QEMU" >/dev/null 2>&1; then
    echo "Set QEMU to an installed qemu-system-riscv64 executable." >&2
    return 1 2>/dev/null || exit 1
fi
export QEMU
unset bin qemu
