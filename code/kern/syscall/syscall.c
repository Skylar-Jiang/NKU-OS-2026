#include <unistd.h>
#include <proc.h>
#include <syscall.h>
#include <trap.h>
#include <stdio.h>
#include <pmm.h>
#include <assert.h>
#include <error.h>

static int sys_exit(uint64_t arg[]);
static int sys_fork(uint64_t arg[]);
static int sys_wait(uint64_t arg[]);
static int sys_exec(uint64_t arg[]);
static int sys_yield(uint64_t arg[]);
static int sys_kill(uint64_t arg[]);
static int sys_getpid(uint64_t arg[]);
static int sys_putc(uint64_t arg[]);
static int sys_pgdir(uint64_t arg[]);

_Static_assert(sizeof(uintptr_t) == sizeof(uint64_t),
               "Lab5 syscall registers and pointers must retain RV64 width");

static int (*syscalls[])(uint64_t arg[]) = {
    [SYS_exit]              sys_exit,
    [SYS_fork]              sys_fork,
    [SYS_wait]              sys_wait,
    [SYS_exec]              sys_exec,
    [SYS_yield]             sys_yield,
    [SYS_kill]              sys_kill,
    [SYS_getpid]            sys_getpid,
    [SYS_putc]              sys_putc,
    [SYS_pgdir]             sys_pgdir,
};

#define NUM_SYSCALLS        ((sizeof(syscalls)) / (sizeof(syscalls[0])))

//lab5 function1 YOUR CODE

static int
sys_exit(uint64_t arg[])
{
    /* 用户ulib.c的exit最终到这里；do_exit会调度离开，不正常返回用户。 */
    return do_exit((int)arg[0]);
}

static int
sys_fork(uint64_t arg[])
{
    (void)arg;
    struct trapframe *tf = current->tf;
    return do_fork(0, tf->gpr.sp, tf);
}

static int
sys_wait(uint64_t arg[])
{
    /* do_wait owns validation/copyout of the user-supplied status address. */
    return do_wait((int)arg[0], (int *)(uintptr_t)arg[1]);
}

static int
sys_exec(uint64_t arg[])
{
    return do_execve((const char *)(uintptr_t)arg[0], (size_t)arg[1],
                     (unsigned char *)(uintptr_t)arg[2], (size_t)arg[3]);
}

static int
sys_yield(uint64_t arg[])
{
    (void)arg;
    return do_yield();
}

static int
sys_kill(uint64_t arg[])
{
    return do_kill((int)arg[0]);
}

static int
sys_getpid(uint64_t arg[])
{
    (void)arg;
    return current->pid;
}

/* 输出单字符：arg[0]对应用户a1，交给cputchar走内核控制台。
 * 调试hello时首次参数0x48就是H；返回0表示本次系统调用完成。 */
static int
sys_putc(uint64_t arg[])
{
    cputchar((int)arg[0]);
    return 0;
}

static int
sys_pgdir(uint64_t arg[])
{
    (void)arg;
    print_pgdir();
    return 0;
}

/* 内核系统调用分发器，不是user/libs/syscall.c中的同名用户封装。
 * 课程ABI：a0=调用号/返回值，a1到a5=参数；不可套用Linux用a7放调用号的约定。
 * 先检查表索引范围与非空项，再分发，最后将负错误码符号扩展写回RV64 a0。 */
void
syscall(void)
{
    assert(current != NULL && current->tf != NULL);
    struct trapframe *tf = current->tf;

    /* Course ABI (not Linux): a0 = number/result, a1..a5 = arguments. */
    uint64_t number = tf->gpr.a0;
    int result = -E_INVAL;
    if (number < NUM_SYSCALLS && syscalls[number] != NULL)
    {
        uint64_t arg[5] = {
            tf->gpr.a1, tf->gpr.a2, tf->gpr.a3, tf->gpr.a4, tf->gpr.a5,
        };
        result = syscalls[number](arg);
    }
    /* Sign-extend int errors into the full RV64 return-value register. */
    tf->gpr.a0 = (uintptr_t)(intptr_t)result;
}
