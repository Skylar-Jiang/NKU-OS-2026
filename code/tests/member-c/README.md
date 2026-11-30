# Lab8 C independent checks

Run from code/: `bash tests/member-c/compile.sh`, then `bash tests/member-c/run_host.sh`.

compile.sh builds the actual RISC-V proc.o. run_host.sh extracts exact production
function bodies, records SHA256, and checks lifecycle control flow under ASan/UBSan.
It uses official PCB/files_struct layouts and substitutes host allocation, mm,
file duplication, IRQ, satp and switch adapters. It does not test disk I/O, real
descriptor operations or RISC-V context switching. 20 checks pass with zero
tracked allocations remaining. build/ is generated and ignored.

Shared previous-lab migration and A/B functions are not yet present in the public
starter. Full QEMU/grade, user fork/FD inheritance and process-exit validation are
integration follow-ups. Pipe is a design artifact, not executable functionality.
