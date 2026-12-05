#include <defs.h>
#include <syscall.h>
#include <stdio.h>
#include <ulib.h>

/* 用户层exit只是封装：sys_exit -> ecall -> 内核sys_exit -> do_exit。
 * 成功退出不会返回本用户程序；下面打印和死循环仅兜底意外返回。 */
void
exit(int error_code) {
    sys_exit(error_code);
    cprintf("BUG: exit failed.\n");
    while (1);
}

int
fork(void) {
    return sys_fork();
}

int
wait(void) {
    return sys_wait(0, NULL);
}

int
waitpid(int pid, int *store) {
    return sys_wait(pid, store);
}

void
yield(void) {
    sys_yield();
}

int
kill(int pid) {
    return sys_kill(pid);
}

int
getpid(void) {
    return sys_getpid();
}

//print_pgdir - print the PDT&PT
void
print_pgdir(void) {
    sys_pgdir();
}

