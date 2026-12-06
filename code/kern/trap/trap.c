#include <defs.h>
#include <mmu.h>
#include <memlayout.h>
#include <clock.h>
#include <trap.h>
#include <riscv.h>
#include <stdio.h>
#include <assert.h>
#include <console.h>
#include <vmm.h>
#include <kdebug.h>
#include <unistd.h>
#include <syscall.h>
#include <error.h>
#include <sched.h>
#include <sync.h>
#include <sbi.h>

#define TICK_NUM 100

static void print_ticks()
{
    cprintf("%d ticks\n", TICK_NUM);
#ifdef DEBUG_GRADE
    cprintf("End of Test.\n");
    panic("EOT: kernel seems ok.");
#endif
}

/* idt_init - initialize IDT to each of the entry points in kern/trap/vectors.S */
void idt_init(void)
{
    extern void __alltraps(void);
    /* Set sscratch register to 0, indicating to exception vector that we are
     * presently executing in the kernel */
    write_csr(sscratch, 0);
    /* Set the exception vector address */
    write_csr(stvec, &__alltraps);
    /* Allow kernel to access user memory */
    set_csr(sstatus, SSTATUS_SUM);
}

/* trap_in_kernel - test if trap happened in kernel */
bool trap_in_kernel(struct trapframe *tf)
{
    return (tf->status & SSTATUS_SPP) != 0;
}

void print_trapframe(struct trapframe *tf)
{
    cprintf("trapframe at %p\n", tf);
    // cprintf("trapframe at 0x%x\n", tf);
    print_regs(&tf->gpr);
    cprintf("  status   0x%08x\n", tf->status);
    cprintf("  epc      0x%08x\n", tf->epc);
    cprintf("  tval 0x%08x\n", tf->tval);
    cprintf("  cause    0x%08x\n", tf->cause);
}

void print_regs(struct pushregs *gpr)
{
    cprintf("  zero     0x%08x\n", gpr->zero);
    cprintf("  ra       0x%08x\n", gpr->ra);
    cprintf("  sp       0x%08x\n", gpr->sp);
    cprintf("  gp       0x%08x\n", gpr->gp);
    cprintf("  tp       0x%08x\n", gpr->tp);
    cprintf("  t0       0x%08x\n", gpr->t0);
    cprintf("  t1       0x%08x\n", gpr->t1);
    cprintf("  t2       0x%08x\n", gpr->t2);
    cprintf("  s0       0x%08x\n", gpr->s0);
    cprintf("  s1       0x%08x\n", gpr->s1);
    cprintf("  a0       0x%08x\n", gpr->a0);
    cprintf("  a1       0x%08x\n", gpr->a1);
    cprintf("  a2       0x%08x\n", gpr->a2);
    cprintf("  a3       0x%08x\n", gpr->a3);
    cprintf("  a4       0x%08x\n", gpr->a4);
    cprintf("  a5       0x%08x\n", gpr->a5);
    cprintf("  a6       0x%08x\n", gpr->a6);
    cprintf("  a7       0x%08x\n", gpr->a7);
    cprintf("  s2       0x%08x\n", gpr->s2);
    cprintf("  s3       0x%08x\n", gpr->s3);
    cprintf("  s4       0x%08x\n", gpr->s4);
    cprintf("  s5       0x%08x\n", gpr->s5);
    cprintf("  s6       0x%08x\n", gpr->s6);
    cprintf("  s7       0x%08x\n", gpr->s7);
    cprintf("  s8       0x%08x\n", gpr->s8);
    cprintf("  s9       0x%08x\n", gpr->s9);
    cprintf("  s10      0x%08x\n", gpr->s10);
    cprintf("  s11      0x%08x\n", gpr->s11);
    cprintf("  t3       0x%08x\n", gpr->t3);
    cprintf("  t4       0x%08x\n", gpr->t4);
    cprintf("  t5       0x%08x\n", gpr->t5);
    cprintf("  t6       0x%08x\n", gpr->t6);
}

extern struct mm_struct *check_mm_struct;

//lab3 请补充你在lab3中的代码

static size_t trap_instruction_length(uintptr_t epc) {
    const volatile uint16_t *instruction = (const volatile uint16_t *)epc;
    return ((*instruction & 0x3) == 0x3) ? 4 : 2;
}

static const char *const irq_level[] = {"User", "Supervisor", "Hypervisor", "Machine"};
static const char *const irq_type[] = {"software", "timer", "external"};

void interrupt_handler(struct trapframe *tf)
{
    intptr_t cause = (tf->cause << 1) >> 1;
    switch (cause)
    {
    case IRQ_U_SOFT: case IRQ_S_SOFT: case IRQ_H_SOFT: case IRQ_M_SOFT:
    case IRQ_U_TIMER:                 case IRQ_H_TIMER: case IRQ_M_TIMER:
    case IRQ_U_EXT:  case IRQ_S_EXT:  case IRQ_H_EXT:  case IRQ_M_EXT:
        cprintf("%s %s interrupt\n", irq_level[cause & 3], irq_type[cause >> 2]);
        break;
    case IRQ_S_TIMER:
        clock_set_next_event();
        ticks++;
        if (ticks % TICK_NUM == 0)
        {
            print_ticks();
            /* trap() schedules on return to user mode, not inside this IRQ. */
            if (current != NULL)
            {
                current->need_resched = 1;
            }
        }
        /* An interrupt resumes the interrupted instruction; do not skip epc. */
        break;
    default:
        print_trapframe(tf);
        break;
    }
}

//lab5 function1 YOUR CODE update exception_handler
/* Keep the inherited exception diagnostics alongside the Lab5 syscall path. */
static size_t
kernel_exec_breakpoint_size(struct trapframe *tf)
{
    /* kernel_execve is still a separate member's task. Its optional ebreak
     * bridge uses the existing T_SYSCALL token in a7, SYS_exec in a0, and
     * name/len/binary/size in a1..a4. An unmarked breakpoint stays a breakpoint.
     */
    if (!trap_in_kernel(tf) || tf->gpr.a7 != T_SYSCALL ||
        tf->gpr.a0 != SYS_exec)
    {
        return 0;
    }

    /* A 32-bit instruction may only be halfword-aligned when C is enabled. */
    const volatile uint16_t *instruction = (const volatile uint16_t *)tf->epc;
    uint16_t low = instruction[0];
    if (low == MATCH_C_EBREAK)
    {
        return 2;
    }
    if (low == (uint16_t)MATCH_EBREAK &&
        instruction[1] == (uint16_t)(MATCH_EBREAK >> 16))
    {
        return 4;
    }
    return 0;
}

static void __noreturn
store_page_fault_abort(struct trapframe *tf, int error)
{
    print_trapframe(tf);
    cprintf("Store page fault: address=0x%016llx, epc=0x%016llx, error=%d\n",
            (unsigned long long)tf->tval, (unsigned long long)tf->epc, error);

    /* A kernel fault or an inconsistent/reserved process is not a user task
     * that the normal process-exit path can safely reclaim.
     */
    if (trap_in_kernel(tf) || current == NULL || current == idleproc ||
        current == initproc || current->state != PROC_RUNNABLE)
    {
        panic("unrecoverable store page fault");
    }

    if (current->flags & PF_EXITING)
    {
        error = -E_KILLED;
    }
    do_exit(error);
    /* Even an unfinished/broken do_exit must not retry the same bad store. */
    panic("do_exit returned after an unhandled store page fault");
}

static void
handle_store_page_fault(struct trapframe *tf)
{
    uintptr_t fault_addr = tf->tval;
    if (current == NULL || current->state != PROC_RUNNABLE)
    {
        store_page_fault_abort(tf, -E_FAULT);
    }

    struct mm_struct *mm = current->mm;
    if (mm == NULL || mm->pgdir == NULL ||
        !USER_ACCESS(fault_addr, fault_addr + 1))
    {
        store_page_fault_abort(tf, -E_FAULT);
    }

    /* A kernel store through a user pointer may also fault on a COW page.
     * SUM must already permit that access; repairing a PTE cannot fix SUM=0.
     * copy_to_user normally resolves COW before using the physical-page alias.
     */
    if (trap_in_kernel(tf) && !(tf->status & SSTATUS_SUM))
    {
        store_page_fault_abort(tf, -E_FAULT);
    }

    /* Memory management alone validates the VMA/PTE and completes the repair. */
    int ret = cow_handle_store_fault(mm, fault_addr);
    if (ret == 0)
    {
        /* Retry the original store in either U or S mode: never advance epc. */
        return;
    }
    if (ret == -E_INVAL)
    {
        store_page_fault_abort(tf, -E_FAULT);
    }
    /* Preserve -E_NO_MEM and other failures; an unrepaired store cannot retry. */
    store_page_fault_abort(tf, ret);
}

/* Lab5异常入口：用户ecall分发系统调用，写页异常尝试COW，非法用户访问按错误处理。
 * scause描述陷入原因；系统调用具体编号仍从保存的a0读取。
 * ecall需跳过原指令；COW成功修复必须保留epc重试，二者不能混用。 */
void exception_handler(struct trapframe *tf)
{
    switch (tf->cause)
    {
    case CAUSE_LOAD_PAGE_FAULT:
        print_trapframe(tf);
        cprintf("Load page fault: address=0x%016llx, epc=0x%016llx, error=%d\n",
                (unsigned long long)tf->tval, (unsigned long long)tf->epc,
                -E_FAULT);
        /* Kernel faults and invalid/reserved processes use the fatal path;
         * an ordinary user's illegal read must terminate only that process.
         */
        if (trap_in_kernel(tf) || current == NULL || current == idleproc ||
            current == initproc || current->state != PROC_RUNNABLE)
        {
            panic("unrecoverable load page fault");
        }
        do_exit(-E_FAULT);
        /* Never retry an unrepaired read, even if the exit path returns. */
        panic("do_exit returned after an unhandled load page fault");
    case CAUSE_STORE_PAGE_FAULT:
        /* Only confirmed COW repair may return and retry the unchanged epc. */
        handle_store_page_fault(tf);
        return;
    /* 用户请求先U->S；可返回调用经sret回U。exit成功则直接调度离开，
     * 不存在“exit成功返回原用户调用点”的正常路径。 */
    case CAUSE_USER_ECALL:
        /* ECALL is always 32 bits. Advance before a handler can replace epc. */
        tf->epc += 4;
        syscall();
        break;
    case CAUSE_ILLEGAL_INSTRUCTION:
        cprintf("Exception: Illegal instruction\n");
        cprintf("  Bad instruction address: 0x%016llx\n", (unsigned long long)tf->epc);
        tf->epc += trap_instruction_length(tf->epc);
        break;
    case CAUSE_BREAKPOINT:
    {
        size_t size = kernel_exec_breakpoint_size(tf);
        if (size != 0)
        {
            /* Successful exec may replace epc/status in this same frame. */
            tf->epc += size;
            syscall();
            break;
        }
        cprintf("Exception: Breakpoint\n");
        cprintf("  Bad instruction address: 0x%016llx\n", (unsigned long long)tf->epc);
        tf->epc += trap_instruction_length(tf->epc);
        break;
    }
    default:
        print_trapframe(tf);
        break;
    }
}


static inline void trap_dispatch(struct trapframe *tf)
{
    if ((intptr_t)tf->cause < 0)
    {
        // interrupts
        interrupt_handler(tf);
    }
    else
    {
        // exceptions
        exception_handler(tf);
    }
}

/* *
 * trap - handles or dispatches an exception/interrupt. if and when trap() returns,
 * the code in kern/trap/trapentry.S restores the old CPU state saved in the
 * trapframe and then uses the iret instruction to return from the exception.
 * */
/* C层统一入口：暂存current->tf，使系统调用能取得这一次的用户现场。
 * 处理后恢复旧tf指针；原来来自U态时，再检查退出标记和need_resched，
 * 必要时退出或调度，然后才允许恢复现场返回用户态。 */
void trap(struct trapframe *tf)
{
    // dispatch based on what type of trap occurred
    //    cputs("some trap");
    if (current == NULL)
    {
        trap_dispatch(tf);
    }
    else
    {
        struct trapframe *otf = current->tf;
        current->tf = tf;

        bool in_kernel = trap_in_kernel(tf);

        trap_dispatch(tf);

        current->tf = otf;
        if (!in_kernel)
        {
            if (current->flags & PF_EXITING)
            {
                do_exit(-E_KILLED);
            }
            if (current->need_resched)
            {
                schedule();
            }
        }
    }
}
