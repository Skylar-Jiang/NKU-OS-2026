# 操作系统实验报告

Lab5：用户进程管理

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| 实验名称 | Lab5：用户进程管理 |
| 小组成员 | 2411788-马传志、2413507-蒋林瀞、2412096-王麒萱 |
| 完成日期 | 2026.11.27 |

表1 实验基本信息

### 小组分工

| 成员 | 负责的练习/模块 |
| --- | --- |
| A 2412096-王麒萱 | 前置代码迁移；功能模块一：系统调用与 Trap；COW 写缺页接入；时钟调度及用户态读缺页处理；分支任务：GDB 调试系统调用以及返回 |
| B 2413507-蒋林瀞 | 功能模块二：用户程序加载及进程初始化；功能模块四：进程退出、等待、让出 CPU 和终止；Challenge 2：用户程序预加载 |
| C 2411788-马传志 | 功能模块三：进程复制及页表输出；Challenge 1：COW 机制及 Dirty COW 分析 |

表2 小组分工

各成员撰写所负责模块、练习和 Challenge 的实现过程、提示词迭代及测试结果。实验目的、整体逻辑、测试截图和总结由三人共同整理。各成员的提示词记录按任务顺序收录在 [提示词记录](prompt.md) 中。

---

## 一、实验目的

1. 掌握用户态和内核态之间的切换方法，理解系统调用的参数传递及返回过程。
2. 理解 ELF 用户程序的加载方式，掌握用户地址空间、用户栈和初始运行现场的设置方法。
3. 掌握用户进程的创建、复制、调度、退出及等待回收方法。
4. 理解写时复制机制，分析页表权限、缺页异常和物理页引用计数之间的关系。

---

## 二、实验环境

| 项目 | 配置 |
| --- | --- |
| 操作系统 | Windows、WSL Ubuntu 22.04 |
| 目标架构 | RISC-V 64 位，Sv39 分页 |
| 交叉编译器 | riscv64-unknown-elf-gcc 15.1.0；SiFive GCC 10.2.0、10.1.0 |
| Binutils | GNU Binutils 2.45 |
| 调试器 | RISC-V GDB 16.3.90.20250610-git；宿主 GDB 12.1 |
| 运行环境 | QEMU 4.1.1 Virt Machine，OpenSBI v0.4 |
| 模拟物理内存 | 128 MiB |
| 编辑器 | VSCode |

表3 软件环境

| 成员 | AI 编程工具 | 底层模型 | 备注 |
| --- | --- | --- | --- |
| A 2412096-王麒萱 | Codex | gpt-6.1-sol | Trap 与系统调用代码、前置代码迁移、双 GDB 调试 |
| B 2413507-蒋林瀞 | Claude Code | Claude Opus 5.5 | 用户程序加载、进程退出与等待代码、专项测试、GDB 调试 |
| C 2411788-马传志 | Codex | gpt-6.1-sol | 进程复制与 COW 代码、隔离测试、GDB 调试 |

表4 AI 工具

**说明：**

- **AI 编程工具**：指具体使用的终端工具、编辑器插件、桌面应用或浏览器界面。
- **底层模型**：指该工具使用的大语言模型及版本。

---

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

本章围绕“让用户程序运行在操作系统之上”展开。Lab4 只有共享内核页表的内核线程，Lab5 需要让程序在 U 态运行，并通过系统调用获得内核服务。整个实验解决三个问题：用户程序怎样进入内存并开始执行，用户程序怎样请求内核服务，用户进程怎样被复制、退出和回收。

Lab5 沿用 Lab4 的内核线程创建和调度机制。先初始化内存、Trap 入口和进程管理模块，再创建 idle、init 两个内核线程。init 创建 user_main，通过 kernel_execve 加载用户程序，最后沿 Trap 返回路径进入 U 态。

```text
kern_init -> pmm_init -> idt_init -> vmm_init -> proc_init -> clock_init -> cpu_idle
                                                    |
                                              idleproc / initproc
                                                         |
                                              kernel_thread(user_main)
                                                         |
                                              kernel_execve -> ebreak
                                                         |
                                              syscall -> do_execve -> load_icode
                                                         |
                                              __trapret -> sret -> 用户程序
```

用户程序通过 ecall 请求内核服务。内核保存异常现场，执行对应的系统调用，再根据进程状态继续运行或切换进程。父进程通过 wait 回收已退出的子进程，init 回收移交给它的孤儿进程。

#### 特权级切换

RISC-V 进入 S 态 Trap 时，将原特权级记录在 SPP，将原 SIE 保存到 SPIE，清除 SIE，并将异常指令地址写入 sepc。软件保存通用寄存器和原栈指针。执行 sret 时，处理器依据 SPP 选择返回特权级，将 SPIE 复制给 SIE，再跳转至 sepc。

| 字段 | 用途 |
| --- | --- |
| `sscratch` | U 态运行期间保存内核栈地址，S 态运行期间设为 0 |
| `sstatus` | 保存 SPP、SPIE、SIE、SUM 等状态位 |
| `sepc` | 保存异常返回地址 |
| `scause` | 记录中断或异常原因 |
| `stval` | 记录异常相关地址 |

表5 Trap 相关 CSR

RV64 的 trapframe 由 32 个通用寄存器槽和 4 个 CSR 槽组成，占 288 字节。系统调用将返回地址增加 4 字节，COW 写缺页修复后保留原地址，使写指令重新执行。时钟中断也保留原地址。

#### 用户地址空间

使用 Sv39 三级页表管理用户虚拟地址。ELF 的 PT_LOAD 段描述文件内容、内存长度、虚拟地址和读写执行权限。先把文件数据复制到相应物理页，再清零 BSS，建立用户栈，最后把 ELF 入口和用户栈顶写入 trapframe。

进程之间共享内核映射。普通 Fork 为子进程创建独立的 mm 和页表，CLONE_VM 共享同一个 mm。mm_count 记录地址空间的使用者数量，Page 引用计数记录物理页的映射引用。

### 3.2 功能的逐步实现

三人按分工并行开发，再按模块依赖顺序集成到 `lab5` 分支：

1. 首先迁移 **Lab2 至 Lab4 的前置代码**：物理页分配、页表映射、kmalloc、Trap 入口、内核线程和调度器。用户进程的页表、内核栈和 PCB 都建立在这些机制之上。
2. 接着完成**功能模块一：系统调用与 Trap**。用户程序只能通过 Trap 进入内核，exec、fork、wait、exit 都要经过系统调用分发；第一个用户程序也要沿 Trap 返回路径进入 U 态。
3. 然后完成**功能模块二：加载第一个用户进程**。有了 Trap 返回路径，内核才能构造用户态现场并执行 sret；用户程序运行起来以后，才能发起其他系统调用。
4. 再完成**功能模块三：复制用户进程**。第一个用户进程运行后，需要通过 fork 创建更多进程，父子进程分别从系统调用返回。
5. 随后完成**功能模块四：退出、等待、让出和终止**。进程创建以后必须能结束并被回收，init 也依靠 do_wait 判断全部用户进程已经退出，进程生命周期由此闭合。
6. 最后实现 **COW Challenge**。在普通 Fork 正确的基础上，把物理页复制推迟到写入时，需要页表权限、引用计数、写缺页异常和内核写用户缓冲区四处配合。

---

## 四、实验内容与实现

### 4.1 迁移 Lab2、Lab3、Lab4 代码

**负责人：** A 2412096-王麒萱

将物理页分配、页表映射、kmalloc、Trap 入口、内核线程和调度代码迁入 Lab5，适配 DTB 内存初始化、页引用及 TLB 刷新。Trap 帧中的异常地址字段使用 tval，线程切换继续通过 context 保存 ra、sp 和 s0～s11。

---

### 4.2 功能模块一：用户态系统调用功能

**负责人：** A 2412096-王麒萱

#### 模块功能描述

**需要实现/修改的函数：**

```c
// kern/trap/trapentry.S
SAVE_ALL / RESTORE_ALL / __alltraps / __trapret
// kern/trap/trap.c
void exception_handler(struct trapframe *tf);
// kern/syscall/syscall.c
void syscall(void);
static int sys_exit(uint64_t arg[]);
static int sys_fork(uint64_t arg[]);
static int sys_wait(uint64_t arg[]);
static int sys_exec(uint64_t arg[]);
static int sys_yield(uint64_t arg[]);
static int sys_kill(uint64_t arg[]);
static int sys_getpid(uint64_t arg[]);
static int sys_putc(uint64_t arg[]);
static int sys_pgdir(uint64_t arg[]);
```

**功能说明：**

本模块把用户态 ecall 接入内核，再把执行结果写回用户态寄存器。Trap 入口根据异常来源切换到内核栈并保存现场，exception_handler 识别用户态 ecall 和内核 exec 请求，syscall 按调用号分发到各个 sys_* 封装函数。sys_* 函数调用功能模块二、三、四提供的 do_* 接口，返回值写回 a0，最后沿 __trapret 和 sret 返回原程序。

#### 4.2.1 保存 Trap 现场

在 `kern/trap/trapentry.S` 中，使用 SAVE_ALL、RESTORE_ALL、__alltraps 和 __trapret 保存、恢复异常现场。将栈帧大小统一为 `36 * REGBYTES`，使用汇编条件判断约束 16 字节对齐。

```asm
csrrw sp, sscratch, sp
bnez sp, _save_context
_restore_kernel_sp:
    csrr sp, sscratch
_save_context:
    addi sp, sp, -TRAPFRAME_SIZE
```

U 态发生 Trap，交换 sp 和 sscratch，使用 sscratch 中的内核栈地址建立 trapframe；S 态发生 Trap，交换得到的 sp 为 0，从 sscratch 取回原内核栈指针。保存通用寄存器以后，使用 `csrrw s0, sscratch, x0` 读出原栈指针，同时清零 sscratch。将 s0 写入下标为 2 的寄存器槽，再保存 status、epc、tval 和 cause。

| 字段 | 字节偏移 |
| --- | ---: |
| `gpr.sp` | 16 |
| `status` | 256 |
| `epc` | 264 |
| `tval` | 272 |
| `cause` | 280 |

表6 Trap 栈帧字段偏移

#### 4.2.2 恢复 Trap 现场

先关闭 SIE，读取栈帧中的 status 和 epc，并清除待写回 status 的 SIE 位。保留 SPIE，由 sret 恢复中断状态。

```asm
csrci sstatus, SSTATUS_SIE
LOAD s1, 32*REGBYTES(sp)
LOAD s2, 33*REGBYTES(sp)
andi s1, s1, ~SSTATUS_SIE
csrw sscratch, zero
andi s0, s1, SSTATUS_SPP
bnez s0, _restore_context
addi s0, sp, TRAPFRAME_SIZE
csrw sscratch, s0
_restore_context:
    csrw sstatus, s1
    csrw sepc, s2
```

根据 SPP 区分返回目标。返回 U 态时将释放 trapframe 后的内核栈地址写入 sscratch，返回 S 态则保持 sscratch 为 0。恢复其余通用寄存器，最后读取下标为 2 的槽恢复 sp。status 和 epc 用于异常返回，tval 和 cause 用于记录异常信息。

在 __alltraps 中将 sp 写入 a0，调用 trap。普通异常返回沿 __trapret 恢复现场；新进程通过 forkrets 将预先构造的 trapframe 地址写入 sp，再跳转到 __trapret，两条路径都以 sret 结束。

#### 4.2.3 系统调用分发

用户态通过 a0 传递系统调用号，a1～a5 传递参数，执行 ecall。内核将 epc 增加 4，再调用 syscall。使用 uint64_t 保存调用号和参数，保留 RV64 指针宽度。

```c
uint64_t number = tf->gpr.a0;
int result = -E_INVAL;
if (number < NUM_SYSCALLS && syscalls[number] != NULL)
{
    uint64_t arg[5] = {
        tf->gpr.a1, tf->gpr.a2, tf->gpr.a3, tf->gpr.a4, tf->gpr.a5,
    };
    result = syscalls[number](arg);
}
tf->gpr.a0 = (uintptr_t)(intptr_t)result;
```

将系统调用号作为分发表下标，先判断范围和函数指针，再传入参数数组。将 int 类型的执行结果符号扩展到 RV64 寄存器宽度，写回 a0。无效调用号返回 -E_INVAL。

| 系统调用 | 内核接口或操作 |
| --- | --- |
| `sys_exit` | `do_exit((int)arg[0])` |
| `sys_fork` | `do_fork(0, tf->gpr.sp, tf)` |
| `sys_wait` | `do_wait`，传入 PID 和退出状态地址 |
| `sys_exec` | `do_execve`，传入程序名称、名称长度、映像地址及大小 |
| `sys_yield` | `do_yield()` |
| `sys_kill` | `do_kill`，传入 PID |
| `sys_getpid` | 返回 `current->pid` |
| `sys_putc` | `cputchar`，返回 0 |
| `sys_pgdir` | `print_pgdir()`，返回 0 |

表7 系统调用分发接口

在 trap 中临时将 current->tf 指向当前异常帧，执行分发，再恢复原指针。用户态返回前读取 PF_EXITING 和 need_resched，分别执行进程退出和重新调度。

#### 4.2.4 内核态系统调用入口

内核通过 ebreak 启动用户程序：a7 为 T_SYSCALL，a0 为 SYS_exec，a1～a4 分别传递名称、长度、映像地址和映像大小。先通过 SPP 和寄存器标记判断是否为内核 exec 请求，再检查指令编码，区分 2 字节的 c.ebreak 和 4 字节的 ebreak。普通断点沿原异常分支执行。

成功加载程序会修改当前 trapframe 中的 epc、status 和 sp，因此在调用 syscall 前先推进断点地址。若加载成功，则通过新的 epc 进入用户程序；若加载失败，则返回原内核调用位置。

#### 4.2.5 时钟调度与用户态读缺页

时钟中断每经过 TICK_NUM 次，将 `current->need_resched` 置 1，由 trap() 在返回用户态前调用 schedule()。用户态读缺页无法处理时，调用 `do_exit(-E_FAULT)` 终止当前进程；内核态读缺页仍按内核异常处理。两处修改的来源见 4.2.7 第二次迭代。

#### 4.2.6 最终提示词

以下为 Trap 现场和系统调用两次任务的最终提示词摘要，完整原文见 prompt.md 成员 A 部分的第 1、2 条。

````markdown
[PROMPT]
任务：修改 kern/trap/trapentry.S、kern/trap/trap.c 和 kern/syscall/syscall.c，完成 Lab5 的
Trap 上下文保存、恢复及用户态与内核态切换，完整实现基础功能模块一，使用户程序能够通过系统调用
进入内核，执行相应的内核服务，并在系统调用结束后恢复执行。
操作要求：必须在项目中修改实际文件。保留已有正确实现、官方注释及实验标记，不修改其他成员负责的
进程管理和内存管理实现，不修改评分脚本及官方测试程序。

[RELY]
kern/trap/trap.h 中的 struct pushregs 和 struct trapframe；trapentry.S 中已有的栈帧布局；
trap.c 中的 exception_handler、trap_dispatch 和 trap；user/libs/syscall.c 中的寄存器约定；
libs/unistd.h 中的系统调用号；proc.c 中的 do_exit、do_fork、do_wait、do_execve、do_yield、
do_kill 和 kernel_execve 接口；RISC-V 的 sscratch、sstatus、sepc、scause、stval 及 sret。
修改前核对实际定义，不使用其他版本 uCore 的接口替换当前工程。

[GUARANTEE]
SAVE_ALL、RESTORE_ALL、__alltraps、__trapret；void exception_handler(struct trapframe *tf);
void syscall(void); 以及 sys_exit、sys_fork、sys_wait、sys_exec、sys_yield、sys_kill、
sys_getpid、sys_putc、sys_pgdir 九个封装函数。不改变已有公开接口。

[SPECIFICATION]
SAVE_ALL：异常来自用户态时切换到当前进程内核栈并保存原用户栈指针；来自内核态时继续使用当前内核栈。
正确维护 sscratch，栈帧布局与 struct trapframe 一致。
RESTORE_ALL：返回用户态时恢复用户栈并设置下次进入内核所需的 sscratch；返回内核态时 sscratch
符合内核态约定。不提前破坏栈帧地址，保留异常处理对 trapframe 的修改。
__trapret：普通 Trap 返回与用户进程首次执行都通过 sret 完成特权级切换和 PC 跳转。
exception_handler：用户态 ecall 更新异常返回地址后进入系统调用；内核态 ebreak 按官方约定识别
kernel_execve 请求；普通断点、非法指令和访存异常不得被识别为系统调用。
syscall：调用号有效时传参并写回结果；无效或未注册时返回错误，不越界访问分发表。正确处理 RV64
参数宽度，不截断地址或指针。
sys_*：按 do_* 的实际声明传递参数，不在封装层访问未经检查的用户地址。
若其他成员的函数尚未完成导致链接失败，记录具体原因，不添加临时替代实现。
````

#### 4.2.7 实现迭代过程

本模块经过三次迭代。

---

##### 第一次迭代

按 Trap 现场和系统调用两次提示词完成 trapentry.S、trap.c 和 syscall.c，trap.o 和 syscall.o 编译通过。

**遇到的问题：**

- 问题：整体链接失败，缺少 do_exit、do_wait、do_execve、do_yield、do_kill 和 print_pgdir。这些函数分别属于成员 B 和成员 C。

**问题解决策略：**

- 提示词要求记录缺失函数，不添加临时替代实现。记录依赖后提交公共基线 a7c7775，待成员 B、C 合入后再运行。

---

##### 第二次迭代

三人代码合并后运行 make grade。

**遇到的问题：**

- 问题 1：spin 测试失败。子进程执行 `while (1);`，父进程一直得不到 CPU，终端只持续输出 `100 ticks`。时钟中断只计数和打印，没有设置 need_resched，trap() 不会在返回用户态前调度。
- 问题 2：faultread 和 faultreadkernel 每项运行约 90 秒才被评分脚本超时结束。用户态读缺页进入异常处理的默认分支，只打印 trapframe 就返回，处理器重新执行同一条访存指令，反复触发异常。评分脚本只检查是否出现 user panic，因此显示通过。

**问题解决策略：**

- 针对问题 1：编写第 5 条提示词，要求在 IRQ_S_TIMER 分支每 TICK_NUM 次设置 need_resched，使用 trap() 中已有的调度逻辑，不在中断分支直接调用调度器。
- 针对问题 2：同一提示词要求用户态无法处理的读缺页调用 do_exit 终止进程，内核态读缺页保持原处理方式，不能通过增加 epc 跳过访存指令，也不能仅依据评分脚本未检测到 panic 就认定通过。修改后 spin 用时 4.1 秒，faultread 和 faultreadkernel 均为 1.0 秒。

---

##### 第三次迭代

**遇到的问题：**

- 问题：使用 GCC 15.1.0 编译时，divzero 测试没有输出 `value is -1.`。GCC 在 -O2 下把 `1 / zero` 折叠，没有生成 DIVW 指令。

**问题解决策略：**

- 在用户程序编译参数 UCFLAGS 中增加 `-fnon-call-exceptions`，保持 -O2 和内核编译参数不变，不修改官方测试程序和评分脚本。修改后 divzero 输出恢复为 -1，make grade 结果为 130/130。

**最终结果：**

经过 3 次迭代，该模块最终：

- 编译通过
- 已通过下文列出的专项检查与整合回归
- 结果与本模块的接口及验证要求一致

**关键改进点总结：**

1. 在 SPECIFICATION 中分别规定用户态和内核态 Trap 的栈切换及 sscratch 约定。
2. 规定无效调用号的处理方式，避免分发表越界和空函数指针。
3. 根据集成测试结果补充时钟调度和用户态读缺页的处理要求。

---

### 4.3 功能模块二：创建加载第一个用户进程功能

**负责人：** B 2413507-蒋林瀞

#### 模块功能描述

**需要实现/修改的函数：**

```c
static struct proc_struct *alloc_proc(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
static int init_main(void *arg);
static int user_main(void *arg);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
void proc_run(struct proc_struct *proc);
```

**功能说明：**

本模块把内核从只运行内核线程推进到运行第一个用户程序。启动时先创建 user_main 内核线程，再装载用户程序并进入 U 态。执行路径如下：

```text
proc_init -> initproc(init_main) -> kernel_thread(user_main)
user_main -> kernel_execve -> ebreak -> trap -> syscall -> sys_exec -> do_execve -> load_icode
__trapret -> sret -> 用户程序入口 0x800020
init_main: do_wait 回收全部子进程 -> 检查进程表与空闲页
```

本模块依赖功能模块一的 Trap 返回路径和系统调用分发，依赖功能模块三的 do_fork 创建 user_main。init_main 通过 do_wait 等待并回收子进程，退出与回收流程见 4.5。

#### 4.3.1 适配 Lab4 进程管理代码

PCB 初始化与页表切换沿用 Lab4 的流程，按 Lab5 的新增字段和用户地址空间进行设置：

1. `alloc_proc` 在清零 PCB 后显式初始化 Lab5 新增字段：

```c
proc->exit_code = 0;
proc->wait_state = 0;
proc->cptr = proc->yptr = proc->optr = NULL;
```

`set_links` 和 `remove_links` 依赖这三个指针的初值为 `NULL`。

2. `proc_run` 通过框架提供的 `lsatp()` 写入 satp，再调用 `flush_tlb()`。`lsatp` 写入 `0x8000000000000000 | (pgdir >> 12)`，即 Sv39 模式。各进程使用 ASID=0，切换页表后刷新全部 TLB。

`kernel_thread` 沿用 Lab4 实现：内核线程以 `SPP=1` 返回 S 态，用户进程由 `load_icode` 重写 trapframe。

#### 4.3.2 解析 ELF 并建立地址空间

`load_icode` 采用先建后换的顺序：在旧地址空间仍然有效时建立完整的新地址空间，全部成功后再切换。用户进程通过 `exec` 传入的程序映像位于旧用户空间，提交前一直可以读取；装载失败时当前进程保持原状，`exec` 返回错误码。

装载分为七步：

```text
(1) 复制并检查 ELF 头           失败: -E_INVAL_ELF，未分配资源
(2) mm_create + setup_pgdir      失败: -E_NO_MEM
(3) 逐个装载 PT_LOAD 段          失败: 销毁新 mm，返回错误码
(4) 检查入口位于可执行段
(5) 建立用户栈
(6) 提交: 安装新 mm，切换 satp，释放旧 mm
(7) 重写 trapframe
```

**ELF 检查。** `--format=binary` 嵌入的程序映像不保证 8 字节对齐，因此先用 `memcpy` 把 ELF 头和程序头复制到局部变量再读取。检查项如下：

| 检查项 | 条件 |
| --- | --- |
| 魔数 | `e_magic == ELF_MAGIC` |
| 程序头 | `e_phnum > 0`，`e_phentsize == sizeof(struct proghdr)` |
| 程序头范围 | `e_phoff <= size`，且 `(size - e_phoff) / sizeof(proghdr) >= e_phnum` |
| 段大小 | `p_filesz <= p_memsz` |
| 文件范围 | `p_offset <= size`，且 `p_filesz <= size - p_offset` |
| 虚拟地址 | `p_va + p_memsz` 不回绕，且位于 `[USERBASE, USERTOP)` |
| 段重叠 | 与已建立的 VMA 不相交，包括共用同一页的情况 |
| 入口 | `e_entry` 位于带 `VM_EXEC` 的 VMA 内 |
| 段数量 | 至少有一个 `PT_LOAD` 段 |

表8 ELF 合法性检查

范围检查都写成减法形式，避免 `p_offset + p_filesz` 等加法溢出后绕过检查。

**权限设置。** 按段标志设置 VMA 和 PTE 权限：

```c
if (p_flags & ELF_PF_X) { *vm_flags |= VM_EXEC;  *perm |= PTE_X; }
if (p_flags & ELF_PF_W) { *vm_flags |= VM_WRITE; *perm |= PTE_W | PTE_R; }
if (p_flags & ELF_PF_R) { *vm_flags |= VM_READ;  *perm |= PTE_R; }
```

RISC-V 规定 W=1、R=0 的组合保留不用，因此可写页同时设置 R。代码段为 R-X，数据段和 BSS 为 RW-。

**段装载。** 用户程序的代码段从 `0x800020` 开始，没有按页对齐。对段覆盖的每一页，先分配新页并整页清零，再复制该页与文件数据区间 `[p_va, p_va + p_filesz)` 的交集：

```c
for (la = ROUNDDOWN(va, PGSIZE); la < end; la += PGSIZE) {
    page = pgdir_alloc_page(mm->pgdir, la, perm);
    memset(page2kva(page), 0, PGSIZE);
    from = max(la, va);
    to = min(la + PGSIZE, va + filesz);
    if (from < to)
        memcpy(kva + (from - la), src + (from - va), to - from);
}
```

整页清零同时处理三种情况：首页中 `p_va` 之前的部分，BSS，以及末页中文件数据之后的部分。testbss 的 BSS 段 `p_filesz=0`、`p_memsz=0x400000`，共 1024 页。

**段重叠检查。** `mm_map` 只用 `find_vma(start)` 判断新区间的起点是否落在已有 VMA 内。若新区间的起点低于已有 VMA 并覆盖它，就会进入 `insert_vma_struct` 的重叠断言，使内核 panic。`load_icode` 在调用 `mm_map` 前遍历全部 VMA，判断区间相交：

```c
if (start < vma->vm_end && vma->vm_start < end)
    return -E_INVAL_ELF;
```

**用户栈。** 映射 `[USTACKTOP - USTACKSIZE, USTACKTOP)` 为 `VM_READ | VM_WRITE | VM_STACK`，并为栈顶 4 页分配物理页。Lab5 没有缺页时按需分配页面的机制，VMA 中其余部分不建立映射，用户栈越界访问会触发缺页异常。

**提交。** 在关中断的临界区内安装新 mm：

```c
mm_count_inc(mm);
current->mm = mm;
current->pgdir = PADDR(mm->pgdir);
lsatp(current->pgdir);
flush_tlb();
```

随后执行 `fence.i`。代码段是内核通过直接映射区写入的，`fence.i` 保证之后从用户地址取到的是新写入的指令。最后调用 `release_mm(old_mm)` 释放旧地址空间的引用。

`release_mm` 将 `mm_count` 减一，减到 0 时依次调用 `exit_mmap`、`put_pgdir`、`mm_destroy`。`mm_count` 记录共享同一地址空间的进程数（`CLONE_VM`），物理页的 `Page::ref` 记录映射该页的页表项数（COW）。`exit_mmap` 撤销映射时按 `Page::ref` 决定是否释放物理页，因此 COW 共享页只在最后一个映射撤销时释放。

**trapframe。** 提交后重写 `current->tf`：

```c
uintptr_t sstatus = read_csr(sstatus);
memset(tf, 0, sizeof(struct trapframe));
tf->gpr.sp = USTACKTOP;
tf->epc = elf.e_entry;
tf->status = (sstatus & ~(SSTATUS_SPP | SSTATUS_SIE)) | SSTATUS_SPIE;
```

- `SPP=0`：`sret` 返回 U 态。
- `SPIE=1`：`sret` 将 SIE 置 1，用户程序运行时开中断。
- `SIE=0`：返回用户态前的内核路径保持关中断。
- `SUM` 等其他位沿用当前值。

**失败回收。** 第 (3)～(5) 步失败时，新 mm 尚未安装，`mm_count` 为 0，依次调用 `exit_mmap`、`put_pgdir`、`mm_destroy`，回收已分配的页面、页表和 VMA。

#### 4.3.3 替换程序映像

`do_execve` 校验参数并复制进程名，再调用 `load_icode`：

```c
if (name == NULL || binary == NULL || size == 0)
    return -E_INVAL;
if (len > PROC_NAME_LEN)
    len = PROC_NAME_LEN;
if (mm != NULL) {
    lock_mm(mm);
    if ((len != 0 && !copy_from_user(mm, local_name, name, len, 0)) ||
        !user_mem_check(mm, (uintptr_t)binary, size, 0)) {
        unlock_mm(mm);
        return -E_INVAL;
    }
    unlock_mm(mm);
} else {
    memcpy(local_name, name, len);
}
if ((ret = load_icode(binary, size)) != 0)
    return ret;
set_proc_name(current, local_name);
```

- 用户进程（`mm != NULL`）传入的指针必须位于自身可读的 VMA 中。
- 内核线程（`mm == NULL`）只能通过 `kernel_execve` 调用，参数是内核镜像中的数据，直接复制。原因见 4.3.6 第一次迭代。
- 进程名截断为 `PROC_NAME_LEN`（15）个字符，复制到以零结尾的局部缓冲区。`load_icode` 提交后会释放旧地址空间，之后不再读取用户内存中的名称。
- `load_icode` 失败时直接返回错误码，PID、进程关系和原映像都不变。

#### 4.3.4 进入用户态

内核启动用户程序时，通过 ebreak 进入已有的 Trap 返回路径。trap.c 使用以下调用约定：`a7 = T_SYSCALL`、`a0 = SYS_exec` 时，异常处理将 `epc` 跳过 `ebreak` 指令，再调用 `syscall()`。`kernel_execve` 按此约定发起 `exec`：

```c
size_t len = strlen(name);
register uintptr_t a0 asm("a0") = SYS_exec;
register uintptr_t a1 asm("a1") = (uintptr_t)name;
register uintptr_t a2 asm("a2") = (uintptr_t)len;
register uintptr_t a3 asm("a3") = (uintptr_t)binary;
register uintptr_t a4 asm("a4") = (uintptr_t)size;
register uintptr_t a7 asm("a7") = T_SYSCALL;
asm volatile("ebreak"
             : "+r"(a0)
             : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a7)
             : "memory");
return (int)a0;
```

执行过程如下：

1. `ebreak` 进入 `__alltraps`，`SAVE_ALL` 在当前内核栈上保存 trapframe，`trap()` 将 `current->tf` 指向它。
2. `syscall()` 调用 `do_execve`，`load_icode` 把这个 trapframe 改写为用户态现场。
3. 返回 `__trapret` 后，`RESTORE_ALL` 发现 `SPP=0`，将内核栈地址写入 `sscratch`，恢复寄存器，执行 `sret` 进入用户程序。

`exec` 成功后不会回到 `kernel_execve`。返回 `kernel_execve` 说明 `exec` 失败，`a0` 中是错误码。进入 Trap 时硬件清除 SIE，`RESTORE_ALL` 再次清除 SIE，切换过程中不会被中断打断。首次 sret 前后的寄存器读数见 4.6.1。

`user_main` 根据编译参数选择程序：

```c
#ifdef TEST
    ret = KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE);
#else
    ret = KERNEL_EXECVE(exit);
#endif
    cprintf("user_main: kernel_execve failed, error %d.\n", ret);
    return ret;
```

`make build-hello` 传入 `-DTEST=hello -DTESTSTART=_binary_obj___user_hello_out_start -DTESTSIZE=...`，评分脚本依次以各测试程序构建内核。`exec` 失败时 `user_main` 返回错误码，经 `kernel_thread_entry` 调用 `do_exit`，由 `initproc` 回收。

`init_main` 创建 `user_main`，循环调用 `do_wait(0, NULL)` 回收全部子进程，包括移交给它的孤儿进程。回收完毕后检查进程表：

```c
assert(initproc->cptr == NULL && initproc->yptr == NULL && initproc->optr == NULL);
assert(nr_process == 2);
assert(list_next(&proc_list) == &(initproc->list_link));
assert(list_prev(&proc_list) == &(initproc->list_link));
```

回收结束后输出创建 `user_main` 前后的空闲页数，要求回收后不多于回收前，并检查 kmalloc 的已分配字节数是否恢复。这样设置的原因见 4.3.6 第二次迭代。

#### 4.3.5 最终提示词

````markdown
[PROMPT]
在 kern/process/proc.c 中完成第一个用户进程的创建和加载：适配 Lab4 的 alloc_proc、proc_run，
实现 load_icode、do_execve、kernel_execve、user_main、init_main。使用官方 Lab5 的 ELF、
页表、VMA 和内存管理接口，不修改成员 A 的 trap.c、trapentry.S 和成员 C 的 do_fork、copy_mm、
vmm.c、pmm.c。先审查 origin/lab5 中已迁移的 Lab4 代码，只改动本人负责的函数。

[RELY]
- struct proc_struct 的 exit_code、wait_state、cptr/yptr/optr；struct elfhdr、struct proghdr、
  ELF_MAGIC、ELF_PT_LOAD、ELF_PF_R/W/X
- mm_create、setup_pgdir、put_pgdir、mm_map、find_vma、pgdir_alloc_page、page2kva、
  exit_mmap、mm_destroy、mm_count_inc/dec、user_mem_check、copy_from_user
- USERBASE、USERTOP、USTACKTOP、USTACKSIZE、PTE_U/R/W/X/V、VM_READ/WRITE/EXEC/STACK
- lsatp、flush_tlb、SSTATUS_SPP/SPIE/SIE
- 成员 A 的 ebreak 约定：a7=T_SYSCALL、a0=SYS_exec、a1..a4=name、len、binary、size；
  trap() 分发期间 current->tf 指向本次 Trap 帧
- Makefile 的 TEST、TESTSTART、TESTSIZE；KERNEL_EXECVE、KERNEL_EXECVE2 宏

[GUARANTEE]
- static int load_icode(unsigned char *binary, size_t size);
- int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
- static int kernel_execve(const char *name, unsigned char *binary, size_t size);
- static int user_main(void *arg);
- static int init_main(void *arg);
- 可以新增仅在 proc.c 内使用的 static 辅助函数，不改变公共接口。

[SPECIFICATION]
load_icode
Pre-Condition：binary 指向长度为 size 的 ELF 映像，位于内核镜像或调用者的用户空间。
Post-Condition：成功时 current 拥有新的 mm，旧 mm 的引用减一，trapframe 指向 ELF 入口、
USTACKTOP，SPP=0、SPIE=1、SIE=0；失败时 current 不变，不遗留页面、页表和 VMA。
Case 1：合法 ELF。按 PT_LOAD 段建立 VMA 和页表映射，段地址可以不按页对齐。
Case 2：p_memsz > p_filesz。首页段前部分、BSS、末页文件数据之后的部分全部清零。
Case 3：非法 ELF。检查魔数、e_phentsize、程序头范围、p_filesz <= p_memsz、文件偏移、
地址回绕、用户地址范围、段与段及段与栈的重叠、入口位于可执行段，返回 -E_INVAL_ELF。
所有范围检查用减法表达，避免加法溢出。映像可能未对齐，先复制头部再读取。
Case 4：内存不足。回收已分配的资源，返回 -E_NO_MEM。
Requirements：在旧地址空间仍有效时建立新地址空间，提交后不再读取 binary。
按段标志设置权限，可写页同时可读。提交后执行 fence.i。

do_execve
Pre-Condition：current->tf 有效。
Post-Condition：成功时保留 PID 和进程关系，进程名为截断后的 name；失败时原映像不变。
Case 1：mm == NULL。参数来自 kernel_execve 的内核数据，直接复制。
Case 2：mm != NULL。name 和 binary 必须位于调用者可读的 VMA 中，否则返回 -E_INVAL。
Requirements：name 截断为 PROC_NAME_LEN 并以零结尾。

kernel_execve
Pre-Condition：当前为 user_main 内核线程，mm == NULL。
Post-Condition：成功时经 __trapret 和 sret 进入 U 态，不返回；失败时返回错误码。
Requirements：按成员 A 的 ebreak 约定传参。绑定 register 变量之后不能再调用函数，
先求出 strlen(name) 再绑定寄存器。

user_main / init_main
Requirements：user_main 按 TEST 宏选择程序，默认运行 exit，失败时返回错误码。
init_main 循环 do_wait(0, NULL) 回收全部子进程，再检查进程链表、nr_process == 2 和空闲页数。
SLOB 分配器不归还 arena 页面，空闲页检查只要求回收后不多于回收前，并输出前后数值。
````

#### 4.3.6 实现迭代过程

本模块经过三次迭代。

---

##### 第一次迭代

按阶段提示词完成 Lab4 代码适配、`load_icode`、`do_execve`、`kernel_execve`、`user_main` 和 `init_main`，编译通过。合并成员 C 的分支后运行 `make qemu`，第一个用户进程没有启动。

**遇到的问题：**

- 问题 1：输出 `user_main: kernel_execve failed, error -3.`，即 `-E_INVAL`。在 `do_execve` 入口打印参数，得到 `name=0x0 len=4`。`mm == NULL` 时，`user_mem_check` 用 `KERN_ACCESS` 检查内核地址：

  ```c
  #define KERNBASE 0xFFFFFFFFC0200000
  #define KMEMSIZE 0x7E00000
  #define KERNTOP  (KERNBASE + KMEMSIZE)
  ```

  `KERNTOP` 的加法超出 64 位，回绕为 `0x8000000`，`KERN_ACCESS` 对任何内核地址都为假，内核线程的参数无法通过检查。
- 问题 2：修正问题 1 后错误码不变，`name` 仍为 0。最初的写法先绑定 `a1`，再调用 `strlen(name)` 给 `a2` 赋值。`strlen` 是普通函数调用，会改写调用者保存寄存器 `a1`。GCC 文档说明，局部 register 变量只在内联汇编的操作数中保证位于指定寄存器，绑定后不能再有函数调用。

**问题解决策略：**

- 针对问题 1：在 SPECIFICATION 中区分两类调用者。`mm == NULL` 的调用者只能是 `kernel_execve`，参数来自内核镜像，直接复制；`mm != NULL` 的调用者才用 `user_mem_check` 检查。`do_wait` 的 `code_store` 按同一规则处理。`memlayout.h` 属于官方公共代码，没有修改。
- 针对问题 2：在 Requirements 中补充“绑定 register 变量之后不能再调用函数”，先求出长度再绑定寄存器。

---

##### 第二次迭代

`make grade` 中 forktest 输出 `forktest pass.`，随后 `init_main` 的断言失败：

```text
assertion failed: nr_free_pages_store == nr_free_pages()
```

**遇到的问题：**

- 问题：回收全部子进程后空闲页比创建前少 3 页。需要判断是页面泄漏还是分配器缓存。

**问题解决策略：**

在临时副本中让 `init_main` 连续运行两轮同一程序，分别记录空闲页数：

| 程序 | 启动时 | 第一轮结束 | 第二轮结束 |
| --- | --- | --- | --- |
| forktest | 31569 | 31566 | 31566 |
| forktree | 31569 | 31567 | 31567 |
| exit、badarg、hello、testbss | 31569 | 31569 | 31569 |

表9 两轮运行的空闲页数

第二轮与第一轮结果相同，说明进程回收没有泄漏页面。forktest 同时存在 32 个子进程，它们的 PCB 和 VMA 由 SLOB 分配。SLOB 按页扩展 arena，释放对象时不把页面归还页分配器，所以空闲页只在第一轮减少。在 SPECIFICATION 中把空闲页检查改为“回收后不多于回收前”，并输出前后数值。

---

##### 第三次迭代

编写专项测试时，构造第二个段从第一个段之下开始并覆盖它的 ELF，内核在 `insert_vma_struct` 的 `check_vma_overlap` 断言处 panic。

**遇到的问题：**

- 问题：`mm_map` 的重叠判断只检查新区间起点是否落在已有 VMA 内。用户程序可以通过 `exec` 传入这样的映像使内核崩溃。

**问题解决策略：**

`vmm.c` 由成员 C 负责，在 `load_icode` 内新增 `map_user_range`，调用 `mm_map` 前检查与全部 VMA 的区间相交，返回 `-E_INVAL_ELF`。在 SPECIFICATION 的 Case 3 中加入段与段、段与栈的重叠检查。

**最终结果：**

经过 3 次迭代，该模块最终：

- 编译通过
- ✅ `make grade` 中依赖本模块的 13 个程序全部通过，专项测试通过
- ✅ GDB 观察到 `sret` 后从 ELF 入口开始执行用户程序

**关键改进点总结：**

1. 在 SPECIFICATION 中区分内核线程和用户进程两类 `exec` 调用者，分别规定参数检查方式。
2. 在 Requirements 中补充内联汇编传参的寄存器约束。
3. 用两轮运行区分页面泄漏和分配器缓存，按实验结果修改空闲页检查。
4. 补充段重叠检查，使非法映像返回错误码。

---

### 4.4 功能模块三：复制用户进程功能

**负责人：** C 2411788-马传志

#### 模块功能描述

**需要实现/修改的函数：**

```c
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);  // kern/process/proc.c
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);        // kern/process/proc.c
static void copy_thread(struct proc_struct *proc, uintptr_t stack, struct trapframe *tf);
int dup_mmap(struct mm_struct *to, struct mm_struct *from);                // kern/mm/vmm.c
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share);  // kern/mm/pmm.c
void print_pgdir(void);                                                    // kern/mm/pmm.c
```

**功能说明：**

本模块把父进程复制成子进程。do_fork 组织整个流程并把子进程接入进程树；copy_mm 决定共享还是复制地址空间；dup_mmap 按 VMA 复制虚拟内存区域；copy_range 按页复制物理页或建立 COW 共享映射。print_pgdir 供 sys_pgdir 输出当前页表。本模块被功能模块一的 sys_fork 调用，也为功能模块二创建 user_main 内核线程。

#### 4.4.1 创建子进程

先判断进程数是否达到 MAX_PROCESS，再分配 PCB、内核栈和地址空间，复制父进程的 trapframe。关中断期间分配 PID、登记哈希表、调用 set_links 建立父子及兄弟关系，最后唤醒子进程。set_links 内部已增加 nr_process，因此不重复计数。

```c
proc->tf = (struct trapframe *)(proc->kstack + KSTACKSIZE) - 1;
*proc->tf = *tf;
proc->tf->gpr.a0 = 0;
proc->tf->gpr.sp = stack ? stack :
    ((tf->status & SSTATUS_SPP) ? (uintptr_t)proc->tf : tf->gpr.sp);
proc->context.ra = (uintptr_t)forkret;
proc->context.sp = (uintptr_t)proc->tf;
```

子进程的 a0 设为 0，父进程通过 syscall 得到子进程 PID。用户栈采用传入地址或父进程原用户 sp；内核线程的零 stack 则使用新 trapframe 地址。子进程首次调度从 forkret 开始执行。

#### 4.4.2 复制地址空间

在 copy_mm 中区分三种情况：内核线程的 mm 为空；CLONE_VM 共享原 mm；普通 Fork 创建新 mm 和根页表，再通过 dup_mmap 复制 VMA 和用户映射。

普通复制模式下，在 copy_range 中逐页查找有效用户叶项，分配新物理页并复制 PGSIZE 字节，再按原权限建立子进程映射。若原页为 COW，复制的新页恢复 W 并清除 COW 标志。`LAB5_COW=0` 对应立即复制，默认使用 COW，COW 模式见 4.7。

若复制中途失败，撤销子地址空间已建立的映射、释放根页表、VMA 和 mm，再回收内核栈及 PCB。只有资源和现场全部建立成功，才登记子进程。

#### 4.4.3 输出页表

使用 pmm.c 中的 print_pgdir 输出当前页表。读取当前 satp，从低位 PPN 计算根页表物理地址。检查 Sv39 模式和根页表所在物理内存范围，递归遍历三级页表。根据叶项所在层级区分 4 KiB、2 MiB 和 1 GiB 映射，输出规范虚拟地址、物理地址及 RWX/U/G/A/D、COW 权限。遍历只读取已有页表项，不分配页面，不修改页表和引用计数。

#### 4.4.4 最终提示词

以下为 C 部分整理后的任务规格，与 prompt.md 对应阶段保持一致。

[PROMPT]

以官方 2026 Lab5 为基线，核对 do_fork、copy_mm、copy_thread、dup_mmap 和 copy_range 的调用关系。先区分内核线程、CLONE_VM 和独立地址空间三条路径，再实现进程复制；保留 A 的 Trap 文件和 B 的装载、退出函数。

[RELY]

proc_struct、mm_struct、vma_struct、trapframe，以及 alloc_proc、setup_kstack、setup_pgdir、set_links、hash_proc、wakeup_proc、mm_create、mm_count、get_pte、page_insert、exit_mmap。字段和函数签名以当前工程为准，注意 set_links 已更新进程计数。

[GUARANTEE]

保持官方接口，父进程成功时得到子 PID，子进程现场的 a0 为 0；失败返回负错误码，已分配资源正确释放。

[SPECIFICATION]

Pre-Condition：父线程有效，分配器和内核映射可用；用户进程有合法 mm，内核线程允许 mm 为 NULL。

Post-Condition：子 PCB、内核栈、trapframe、上下文、父子关系、PID 登记及地址空间关系一致。

Cases：内核线程、共享整个 mm、独立复制 mm、各阶段分配失败和部分复制后失败。

Requirements：

- 区分共享 mm 的引用计数与物理页映射的引用计数，不重复增加进程总数。
- 先完成可能失败的分配，再在临界区登记 PID 和链表；失败时按资源获取的逆序清理。
- 检查子进程返回值、用户栈指针、内核线程栈及首次运行入口。
- 用实际函数检查页号、引用、计数、父子链和失败后的资源恢复，不只看返回值。

#### 4.4.5 实现迭代过程

本模块经过三次迭代。

---

##### 第一次迭代

按提示词完成 do_fork、copy_mm、copy_thread、dup_mmap 和 copy_range（02aaf68）。

**遇到的问题：**

- 问题：开发时成员 A 的系统调用和成员 B 的加载、退出函数尚未完成，正式内核无法链接，不能用用户程序验证 Fork。

**问题解决策略：**

- 提示词要求用实际生产函数验证。建立隔离测试环境：链接真实的 pmm.c、vmm.c，测试代码直接包含真实 proc.c，只替换页分配器、kmalloc、alloc_proc 和调度入口，在 QEMU 的 S 态运行。COW 配置 52 项、立即复制配置 8 项检查通过（c95b4a2）。

---

##### 第二次迭代

三人代码合并时发现以下问题。

**遇到的问题：**

- 问题 1：成员 A 与成员 C 都迁移了 page_init、page_insert、page_remove，合并后出现重复定义。
- 问题 2：成员 C 分支中的 default_pmm.c 缺少 `default_pmm_manager` 定义，链接报 undefined reference。
- 问题 3：内核的 print_pgdir 尚未实现，sys_pgdir 无法链接。

**问题解决策略：**

- 针对问题 1、2：合并时保留一份前置实现，使用公共分支的 First-Fit 分配器及 `default_pmm_manager`（d0e54d5）。
- 针对问题 3：在 pmm.c 实现 print_pgdir（217da79），新增 5 项 QEMU 断言，覆盖用户根页表及 COW 位、2 MiB 与 1 GiB 叶项、规范高位地址、无状态修改和资源回收。COW 配置增至 57 项、立即复制配置增至 13 项，均通过。

---

##### 第三次迭代

**遇到的问题：**

- 问题：合入成员 B 的代码后，隔离测试自带的 alloc_proc 替代函数与正式实现重复定义，测试脚本编译失败。

**问题解决策略：**

- 测试脚本自动识别正式的 alloc_proc，禁用替代函数，不改动生产 proc.c（44dbbc3）。之后 COW 配置 57 项、立即复制配置 13 项检查通过，完整 make grade 结果为 130/130。

**最终结果：**

经过 3 次迭代，该模块最终：

- 编译通过
- 已通过下文列出的专项检查与整合回归
- 结果与本模块的接口及验证要求一致

**关键改进点总结：**

1. 在 Requirements 中规定先完成可失败的分配再登记子进程，失败时按逆序清理。
2. 明确 set_links 已包含进程计数，避免重复增加 nr_process。
3. 在依赖未完成时使用真实生产函数的隔离测试，集成后再用官方测试回归。

---

### 4.5 功能模块四：其余系统调用功能

**负责人：** B 2413507-蒋林瀞

#### 模块功能描述

**需要实现/修改的函数：**

```c
int do_exit(int error_code);
int do_wait(int pid, int *code_store);
int do_yield(void);
int do_kill(int pid);
```

**功能说明：**

本模块完成进程生命周期的收尾：退出、等待回收、让出 CPU 和终止。各函数通过以下调用进入：

| 函数 | 调用来源 |
| --- | --- |
| `do_exit` | `sys_exit`；`trap()` 发现 `PF_EXITING`；内核线程函数返回后的 `kernel_thread_entry` |
| `do_wait` | `sys_wait`；`init_main` |
| `do_yield` | `sys_yield` |
| `do_kill` | `sys_kill` |

表10 调用来源

#### 4.5.1 进程退出

`do_exit` 的处理顺序如下：

1. `idleproc` 或 `initproc` 调用时 panic，与官方框架一致。
2. 若 `current->mm` 非空，先写入 `boot_pgdir_pa` 切换到内核页表，再调用 `release_mm`。正在使用的页表不能在切换之前释放。
3. 关中断，将状态设为 `PROC_ZOMBIE`，记录 `exit_code`。
4. 父进程的 `wait_state` 为 `WT_CHILD` 时唤醒父进程。
5. 将全部子进程移交给 `initproc`。
6. 恢复先前的中断状态，调用 schedule 切换进程。

移交子进程时，从 `current->cptr` 逐个取下，插入 `initproc` 子进程链表的头部，与 `set_links` 的插入方式相同：

```c
while (current->cptr != NULL) {
    proc = current->cptr;
    current->cptr = proc->optr;
    proc->yptr = NULL;
    if ((proc->optr = initproc->cptr) != NULL)
        initproc->cptr->yptr = proc;
    proc->parent = initproc;
    initproc->cptr = proc;
    if (proc->state == PROC_ZOMBIE && initproc->wait_state == WT_CHILD)
        wakeup_proc(initproc);
}
```

移交的子进程中若有僵尸进程，并且 `initproc` 正在等待，就唤醒 `initproc` 回收它。

`do_exit` 执行时仍在使用自己的内核栈，`schedule()` 和 `switch_to` 还要把寄存器保存到自己 PCB 的 `context` 中，父进程回收时也要从 PCB 读取 `exit_code`。因此内核栈和 PCB 都由 `do_wait` 释放。

#### 4.5.2 等待与回收

`do_wait` 的流程如下：

```text
检查 code_store                     用户进程: 必须可写，否则 -E_INVAL
repeat:
  关中断
  pid != 0: find_proc(pid)，且 parent == current
  pid == 0: 遍历 current->cptr 链表
  找到僵尸子进程 -> found
  有子进程但都未退出 -> SLEEPING + WT_CHILD，开中断，schedule()
                         被唤醒后若 PF_EXITING -> do_exit(-E_KILLED)
                         goto repeat
  没有子进程 -> 开中断，返回 -E_BAD_PROC
found:
  写回 exit_code                    写入失败: 返回 -E_INVAL，不回收
  关中断 { unhash_proc; remove_links }
  put_kstack; kfree
```

- **丢失唤醒。** 检查子进程状态和设置 `PROC_SLEEPING` 放在同一个关中断区间内。子进程的 `do_exit` 在检查之前执行，就会被这次检查发现；在之后执行，父进程已经处于 `WT_CHILD`，会被唤醒。
- **非法 PID。** `find_proc` 只接受 `0 < pid < MAX_PID`，`do_wait(-1, NULL)` 返回 `-E_BAD_PROC`。
- **写回退出码。** 用户进程通过 `copy_to_user` 写入。fork 后父进程的栈页处于 COW 共享状态。`copy_to_user` 先调用成员 C 的 `do_cow_fault` 解除共享：页面引用数大于 1 时为父进程复制新页，等于 1 时恢复写权限。之后再写入，子进程的页面不受影响。写入失败时子进程保留为僵尸态，之后的合法等待仍能回收它。
- **重复回收。** `unhash_proc` 和 `remove_links` 删除记录后，`find_proc` 和子进程链表都找不到该进程，第二次等待返回 `-E_BAD_PROC`。`remove_links` 中包含 `nr_process--`，不再重复计数。

#### 4.5.3 让出 CPU 与终止进程

`do_yield` 只设置 `current->need_resched = 1` 并返回 0。用户进程从系统调用返回前，`trap()` 检查该标志并调用 `schedule()`，当前进程保持 `PROC_RUNNABLE`。

`do_kill` 设置退出标志，由目标进程自己完成退出：

```c
if ((proc = find_proc(pid)) != NULL && proc != initproc) {
    if ((proc->flags & PF_EXITING) || proc->state == PROC_ZOMBIE)
        ret = -E_KILLED;
    else {
        proc->flags |= PF_EXITING;
        if (proc->wait_state & WT_INTERRUPTED)
            wakeup_proc(proc);
        ret = 0;
    }
}
```

| 目标 | 返回值 |
| --- | --- |
| 不存在或 PID 非法，包括 -1、0 | `-E_INVAL` |
| `initproc` | `-E_INVAL` |
| 已标记退出或已是僵尸态 | `-E_KILLED` |
| 其他进程 | 0 |

表11 do_kill 返回值

被终止的进程有两条退出路径：

- 运行中的进程在下一次从 Trap 返回用户态前，由 `trap()` 检查 `PF_EXITING` 并调用 `do_exit(-E_KILLED)`。
- 在 `do_wait` 中睡眠的进程，`wait_state` 为 `WT_CHILD`，含 `WT_INTERRUPTED` 位，被 `do_kill` 唤醒后检查 `PF_EXITING` 并退出。

`do_kill` 不释放目标进程的任何资源。目标进程此时仍在运行或睡眠，内核栈仍在使用。

#### 4.5.4 最终提示词

````markdown
[PROMPT]
在 kern/process/proc.c 中实现 do_exit、do_wait、do_yield、do_kill，完成进程生命周期闭环。
遵循现有进程树、PID 哈希表、等待状态和调度机制，不修改成员 C 的进程创建代码，不重复释放资源。

[RELY]
- PROC_SLEEPING、PROC_RUNNABLE、PROC_ZOMBIE；PF_EXITING、WT_CHILD、WT_INTERRUPTED
- current、idleproc、initproc；parent、cptr、yptr、optr；exit_code、wait_state、need_resched
- find_proc、set_links、remove_links（含 nr_process--）、unhash_proc、wakeup_proc、schedule
- release_mm（mm_count 减到 0 时 exit_mmap、put_pgdir、mm_destroy）、put_kstack、kfree
- user_mem_check；成员 C 的 copy_to_user，写入前解除目标页的 COW 共享
- 成员 A 的 trap()：返回用户态前检查 PF_EXITING 和 need_resched
- 错误码 -E_INVAL、-E_BAD_PROC、-E_KILLED

[GUARANTEE]
- int do_exit(int error_code);
- int do_wait(int pid, int *code_store);
- int do_yield(void);
- int do_kill(int pid);

[SPECIFICATION]
do_exit
Pre-Condition：current 不是 idleproc 或 initproc，否则 panic。
Post-Condition：用户地址空间引用已释放，进程为僵尸态并记录退出码，子进程已移交 initproc，
不再被调度。
Case 1：mm 非空。先切换到 boot_pgdir_pa，再释放 mm；mm 只在最后一个引用释放时销毁。
Case 2：有子进程。全部移交 initproc，有僵尸子进程且 initproc 在等待时唤醒 initproc。
Case 3：父进程在等待。唤醒父进程。
Requirements：不释放内核栈和 PCB；状态转换、进程树修改和唤醒在同一关中断区间内完成。

do_wait
Pre-Condition：current 请求等待 pid 指定的子进程，pid == 0 表示任意子进程。
Post-Condition：成功时回收一个僵尸子进程并写回退出码。
Case 1：目标已退出。写回退出码，删除哈希表和进程树记录，释放内核栈和 PCB，返回 0。
Case 2：有子进程但都未退出。设置 SLEEPING 和 WT_CHILD 后调度，被唤醒后重新检查。
Case 3：没有符合条件的子进程，或 pid 非法。返回 -E_BAD_PROC，包括 do_wait(-1, NULL)。
Case 4：code_store 不可写。返回 -E_INVAL，不回收子进程。
Case 5：等待期间被 kill。被唤醒后调用 do_exit(-E_KILLED)。
Requirements：检查和睡眠在同一关中断区间内完成，避免丢失唤醒；通过 copy_to_user 写回，
不绕过 COW 写保护；mm == NULL 的内核线程调用者传入的是内核指针，直接写入。

do_yield
Post-Condition：need_resched = 1，返回 0。

do_kill
Case 1：目标存在且未退出。设置 PF_EXITING，返回 0。
Case 2：目标在可中断等待中。唤醒目标。
Case 3：目标不存在、pid 非法或为 initproc，返回 -E_INVAL；已标记退出或已是僵尸态，
返回 -E_KILLED。do_kill(-1) 必须返回 -E_INVAL。
Requirements：不释放目标进程的内核栈和 PCB。
````

#### 4.5.5 实现迭代过程

本模块经过两次迭代。

---

##### 第一次迭代

按提示词完成四个函数。合并成员 C 的代码后运行 `make grade`，exit、badarg、yield、forktest 的进程输出正确，spin 测试失败。

**遇到的问题：**

- 问题 1：spin 的子进程执行 `while (1);`，父进程一直得不到 CPU。原因是时钟中断处理没有设置 `need_resched`，该代码属于成员 A 的 `trap.c`，修复过程见 4.2.7 第二次迭代。
- 问题 2：`init_main` 以内核线程身份调用 `do_wait`，与 4.3.6 问题 1 相同，`mm == NULL` 时 `user_mem_check` 不能检查内核指针。

**问题解决策略：**

- 针对问题 1：本模块的代码不需要修改，记录复现方法和建议后交给成员 A。
- 针对问题 2：在 SPECIFICATION 中补充内核线程调用者的规则，`code_store` 为内核指针时直接写入。

---

##### 第二次迭代

官方测试程序无法覆盖等待中被 kill、孤儿进程移交、退出码写入 COW 页面等情况。编写内核态和用户态专项测试，测试内容见 5.4，没有发现新的问题。

**最终结果：**

经过 2 次迭代，该模块最终：

- 编译通过
- ✅ yield、badarg、exit、spin、forktest，以及评分以外的 forktree、waitkill 均运行通过
- ✅ 专项测试中退出、等待、终止的全部检查通过，回收后空闲页数与创建前相同

**关键改进点总结：**

1. 在 SPECIFICATION 中写明检查与睡眠的原子性，避免丢失唤醒。
2. 写回退出码失败时不回收子进程。
3. 规定 `do_kill` 只设置标志和唤醒，资源释放由目标进程和父进程完成。

---

### 4.6 练习：GDB 调试系统调用以及返回

**负责人：** A 2412096-王麒萱

#### 4.6.1 首次进入用户态

在 kernel_execve 的 ebreak 处设置断点，读取系统调用参数。a0=4 对应 SYS_exec，a7=0x80 对应 T_SYSCALL，a1 指向 hello 名称，a2=5，a3 指向 ELF，a4=0x8af0。

![kernel_execve 断点及寄存器](images/gdb-03-kernel-execve.png)

图4-1 kernel_execve 断点及寄存器

沿 syscall、do_execve 和 load_icode 继续执行，读取装载后的 trapframe：sp=0x80000000，epc=0x800020，status=0x8000000000046020，对应 SPP=0、SPIE=1、SIE=0。

![装载后的用户进程初始现场](images/gdb-04-load-icode.png)

图4-2 装载后的用户进程初始现场

在 __trapret 的 sret 指令前停止，PC 为 0xffffffffc0200f8c，sepc 为 0x800020，sp 已恢复为用户栈顶 0x80000000，sscratch 保存内核栈顶 0xffffffffc049fec0。

![首次 sret 执行前](images/gdb-05-first-sret-before.png)

图4-3 首次 sret 执行前

单步执行 sret，PC 变为 0x800020，用户 sp 保持 0x80000000，开始执行 ELF 入口处的指令。

![首次 sret 执行后](images/gdb-06-first-sret-after.png)

图4-4 首次 sret 执行后

#### 4.6.2 系统调用与 Trap 返回

在用户系统调用封装的 ecall 处设置断点。PC=0x8000a0，a0=0x1e 对应 SYS_putc，a1=0x48 对应字符 H，用户 sp=0x7ffffe50。

![用户 ecall 前的参数](images/gdb-07-ecall-before.png)

图4-5 用户 ecall 前的参数

进入 __alltraps 后执行栈交换，sp 变为内核栈顶 0xffffffffc049fec0，sscratch 保存原用户 sp=0x7ffffe50。此时 sepc=0x8000a0、scause=8，下一条指令将 sp 减去 288，为 trapframe 留出空间。

![SAVE_ALL 交换用户栈和内核栈](images/gdb-09-save-all.png)

图4-6 SAVE_ALL 交换用户栈和内核栈

保存现场后进入 trap，当前帧地址为 0xffffffffc049fda0。读到保存的用户 sp=0x7ffffe50、epc=0x8000a0、cause=8，sscratch 已清零。内核栈顶与栈帧相差 0x120，即 288 字节，与 struct trapframe 的布局一致。

![内核栈中的 trapframe](images/gdb-10-trapframe.png)

图4-7 内核栈中的 trapframe

在 syscall 中读取调用号和参数，a0=0x1e、a1=0x48，epc 已推进到 0x8000a4。调用栈经过 __alltraps、trap、trap_dispatch 和 exception_handler，再到 syscall。

![系统调用分发及调用栈](images/gdb-11-syscall.png)

图4-8 系统调用分发及调用栈

sys_putc 输出字符后返回 0，trapframe 中的 a0 也变为 0，epc 保持 0x8000a4。

![系统调用返回值](images/gdb-12-syscall-return.png)

图4-9 系统调用返回值

沿 RESTORE_ALL 恢复通用寄存器和 CSR，在 sret 前读到用户 sp=0x7ffffe50、sepc=0x8000a4、sscratch=0xffffffffc049fec0。

![系统调用返回前的 sret](images/gdb-14-sret-before.png)

图4-10 系统调用返回前的 sret

单步后 PC=0x8000a4、a0=0，下一条指令为 `sd a0,28(sp)`。执行流从 ecall 的下一条指令继续，用户栈指针与进入内核前一致。

![sret 后恢复用户程序](images/gdb-15-sret-after.png)

图4-11 sret 后恢复用户程序

#### 4.6.3 双 GDB 观察 QEMU 处理 ecall 和 sret

使用 RISC-V GDB 调试内核，同时使用宿主 GDB 调试带符号的 QEMU。上窗观察 QEMU 的虚拟 CPU 状态，下窗观察用户程序的寄存器和指令。

![客户机与宿主双 GDB](images/gdb-17-dual-gdb.png)

图4-12 客户机与宿主双 GDB

在 QEMU 的指令翻译路径设置断点，调用栈经过 decode_opc、riscv_tr_translate_insn、translator_loop、gen_intermediate_code 和 tb_gen_code，最后回到 cpu_exec。

![QEMU 译码及翻译块生成调用链](images/gdb-18-qemu-ecall-translate.png)

图4-13 QEMU 译码及翻译块生成调用链

异常分发入口读到异常号 8、priv=0、PC=0x8000a0。委托到 S 态后，priv=1，PC 指向 0xffffffffc0200ebc，sepc=0x8000a0，scause=8。sp 和 sscratch 保持进入异常前的值，随后由内核入口交换栈指针。

![QEMU 将 ecall 异常委托到 S 态](images/gdb-19-qemu-exception.png)

图4-14 QEMU 将 ecall 异常委托到 S 态

在 helper_sret 中继续单步，priv 从 1 变为 0，mstatus 从 0x8000000000046020 变为 0x8000000000046002。QEMU 4.1.1 的实现将 SIE 恢复为 1，并将 SPIE、SPP 清为 0。helper 返回后，生成代码把返回地址写入客户机 PC。

![QEMU 执行 sret](images/gdb-20-qemu-sret.png)

图4-15 QEMU 执行 sret

#### 4.6.4 TCG 指令翻译

观察同一组指令的 in_asm、op 和 out_asm，分别对应 RISC-V 指令、TCG 中间操作和 x86-64 宿主指令。in_asm 中读到 ecall 的编码为 00000073，sret 的编码为 10200073。

![RISC-V ecall 与 sret 指令](images/gdb-21-tcg-in-asm.png)

图4-16 RISC-V ecall 与 sret 指令

TCG 中间操作先把 0x8000a0 写入 PC，再装入异常号 8，调用 raise_exception。sret 路径调用对应的 helper，把返回值作为新的客户机 PC。

![TCG 中间操作](images/gdb-22-tcg-op.png)

图4-17 TCG 中间操作

宿主指令把客户机 PC 写入 `0x200(%rbp)`，通过 rdi、esi 传递环境指针和异常号，再调用异常 helper。sret 返回后，使用 `movq %rax,0x200(%rbp)` 写回目标地址。沿这三个层次，可以把用户 ecall、内核异常入口和返回用户程序的过程对应起来。

![TCG 生成的 x86-64 指令](images/gdb-23-tcg-out-asm.png)

图4-18 TCG 生成的 x86-64 指令

Lab2 的双 GDB 实验观察虚拟地址翻译，同样经过 TCG。翻译块中的访存指令先查 QEMU 的软件 TLB，未命中时调用 helper，由 helper 遍历客户机页表得到物理地址。两次实验的区别在于入口：ecall 在翻译阶段就生成对异常 helper 的调用，访存指令只在 TLB 未命中时才调用页表遍历 helper。

#### 4.6.5 用户态和内核态切换小结

用户程序执行 ecall，处理器根据异常委托和入口配置进入 S 态，将原 PC 保存到 sepc，同时记录原特权级和中断状态。软件交换 sscratch 与 sp，转入内核栈并保存通用寄存器。执行内核服务后恢复寄存器和 CSR，通过 sret 返回。

第一个用户程序由内核构造初始现场，把用户入口、用户栈和 SPP=0 写入 trapframe，再执行 sret 完成特权级和 PC 的切换。普通跳转指令只改变 PC，sret 则根据保存的状态同时恢复执行权限。

系统调用返回时，epc 指向 ecall 的下一条指令；COW 写缺页修复后，epc 仍指向原写入指令，处理器重新执行该指令。两种情况分别对应请求已经完成和访存条件已经修复。

---

### 4.7 Challenge 1：实现 Copy on Write 机制

**负责人：** C 2411788-马传志；Trap 接口负责人：A 2412096-王麒萱

#### 4.7.1 设计思路

立即复制需要为每个有效数据页分配物理页并复制数据，Fork 开销与已映射数据量相关。COW 让父子进程通过各自页表共享物理页，把复制推迟到实际写入。父子中的一方写入时，通过写缺页建立独立副本；共享页的引用计数降到 1 时，直接恢复原页写权限。

COW 需要同时维护 PTE 权限、物理页引用计数和 TLB。父项清除 W 后刷新原地址翻译，撤销映射时减少物理页引用，最后一个映射撤销后释放物理页。真正的只读页按 VMA 的原访问权限处理。

#### 4.7.2 建立共享映射

使用 PTE 软件保留位 0x100 表示 PTE_COW。普通 Fork 创建独立的子页表，父子进程暂时共享数据物理页。若原页可写或已经标记 COW，将父子页表项的 W 清零并设置 COW，通过 page_insert 增加物理页引用计数。真正只读的页面继续保持只读，不能因 Fork 获得写权限。

```c
if (perm & (PTE_W | PTE_COW)) perm = (perm & ~PTE_W) | PTE_COW;
bool flag;
local_intr_save(flag);
int ret = page_insert(to, page, addr, perm);
if (ret != 0) { local_intr_restore(flag); return ret; }
*src = pte_create(page2ppn(page), perm);
tlb_invalidate(from, addr);
local_intr_restore(flag);
```

先插入子映射，再修改父页表项，避免本页插入失败却提前改变父项。修改父项后刷新相应的 TLB 翻译。

#### 4.7.3 修复写缺页

写入受保护的 COW 页会产生 Store Page Fault。先判断 VMA 是否允许写入，再检查 PTE 的 V、U、R、COW 位和 W 位。引用计数为 1 时直接恢复原页写权限；引用大于 1 时分配新页，复制原页数据并替换写入进程的映射。

```c
uint32_t perm = ((*pte & 0x3ff) | PTE_W) & ~PTE_COW;
if (page_ref(old) == 1) {
    *pte = pte_create(page2ppn(old), perm);
    tlb_invalidate(mm->pgdir, va);
    ret = 0;
} else if (page_ref(old) > 1) {
    struct Page *copy = alloc_page();
    if (copy == NULL) { ret = -E_NO_MEM; goto out; }
    memcpy(page2kva(copy), page2kva(old), PGSIZE);
    ret = page_insert(mm->pgdir, copy, va, perm);
    if (ret != 0) free_page(copy);
}
```

#### 4.7.4 接入 Trap 异常分支

在 exception_handler 的 CAUSE_STORE_PAGE_FAULT 分支中，通过 handle_store_page_fault 读取 current->mm 和 tf->tval。检查进程状态、地址范围和页表。S 态访问用户缓冲区还需要检查原 status 的 SUM 位。

写缺页通过 `int cow_handle_store_fault(struct mm_struct *mm, uintptr_t fault_addr)` 处理，接口声明在 vmm.h。返回 0 表示页面修复成功，-E_INVAL 表示非法写入，-E_NO_MEM 表示分配失败。

```c
int ret = cow_handle_store_fault(mm, fault_addr);
if (ret == 0)
{
    return;
}
if (ret == -E_INVAL)
{
    store_page_fault_abort(tf, -E_FAULT);
}
store_page_fault_abort(tf, ret);
```

成功分支直接返回，epc 保持原值，恢复现场后重新执行写入指令。失败分支打印地址和错误码，普通用户进程调用 do_exit，内核不可恢复异常进入 panic。页复制、引用更新及 TLB 刷新均在内存管理模块中进行。

#### 4.7.5 内核写入用户缓冲区

内核可以通过物理页的内核别名写入用户数据，因此不能只依赖用户页表的写保护。在 copy_to_user 中先逐页检查用户映射和写权限，遇到 COW 页调用 do_cow_fault。所有目标页均可写后，再按页内偏移分段复制数据。若跨页写入所需的分配失败，返回错误，保持用户缓冲区原数据。

#### 4.7.6 COW 状态转换

```mermaid
stateDiagram-v2
    state "独占可写 W=1 COW=0" as Private
    state "共享只读 W=0 COW=1" as Shared
    state "单引用只读 COW" as Last
    state "真实只读 W=0 COW=0" as Readonly
    state "映射撤销" as Removed
    Private --> Shared: Fork 共享并增加引用
    Shared --> Shared: 再次 Fork
    Shared --> Private: 写入且引用大于1 分配复制
    Shared --> Last: 其他映射撤销后只剩一引用
    Last --> Private: 写入 原页恢复W
    Private --> Removed: 解除映射 引用归零释放
    Shared --> Removed: 解除当前映射 减少引用
    Readonly --> Readonly: 写入被拒绝
```

图4-19 单个映射的 COW 状态转换

图中描述单个映射。多引用写入创建的新独占页不会使其他进程的原映射自动变为可写。Fork 失败后父项允许保留单引用 COW，下一次写入再恢复权限；失败路径保证数据、引用和资源一致，不要求父 PTE 恢复到完全相同的位模式。

#### 4.7.7 整合版用户进程 COW 验证

使用小组最终内核和新增的 `user/cowproof.c`，通过实际用户态 fork、写缺页、Trap 和 sret 验证 COW；没有替换物理页分配器、调度器或 Trap 入口。父进程 PID=2，子进程 PID=3。调试命令保存在 `code/tools/member-c/tests/integrated-cow.gdb`，运行脚本为同目录的 `integrated-cow.sh`，完整记录在 `code/tools/member-c/evidence/integrated-cow-gdb.log` 与 `integrated-cow-qemu.log`。

以下三张图是现场 GDB 调试暂停时截取的终端窗口，分别对应写缺页处理前、修复后返回用户态前、用户写指令重试后。

![写入前：用户态写缺页与共享页面](images/cow-terminal-before.png)

图4-20 写缺页处理前

在 `cow_handle_store_fault` 入口暂停，`scause=15`、`SPP=0`，确认异常来自用户态写入。父子进程的 VA=0x801000 均映射到 PA=0x804c0000，W=0、COW=1，物理页引用数为 2，数据均为 0x44。

![修复后：子进程获得独立页面](images/cow-terminal-after.png)

图4-21 写缺页修复后

在正式 Trap 返回入口 `__trapret` 暂停，子页 PA 变为 0x804cf000，W=1、COW=0；父页保留原映射，两个物理页引用数均为 1。EPC 始终为 0x800582，原指令为 `sb a3,0(a4)`。此时尚未 sret 重试，因此两页仍为 0x44。

![重试后：父子数据隔离](images/cow-terminal-isolation.png)

图4-22 写指令重试后

在原用户写指令之后的 PC=0x800586 暂停。通过 QEMU monitor 的 `xp /1bx` 直接读取物理内存，父页为 0x44、子页为 0x55；子进程自身 VA=0x801000 的读数也为 0x55，确认实际完成写入且父数据保持不变。此处直接读物理页，避免用户态下 GDB 无法访问内核高位虚拟别名的问题。

继续运行后，QEMU 输出 `cowproof: child data=0x55`、`cowproof: parent data=0x44 (unchanged)`、`cowproof pass.` 和 `init check memory pass.`。用户进程回收前后空闲页均为 31558，资源恢复。加入该用户测试后重新执行完整 `make grade`，结果为 130/130。

#### 4.7.8 Dirty COW 分析

Dirty COW（CVE-2016-5195）是 Linux mm/gup.c 中与写时复制处理有关的竞态，可使只读私有映射被越权写入。页的身份、写访问意图和 COW 处理结果在重试及并发变化中失去一致性，使写入落到原本共享的只读物理页。[NVD](https://nvd.nist.gov/vuln/detail/CVE-2016-5195)

当前 ucore 没有对应 Linux 的文件映射、GUP、madvise 等接口，不能复现原漏洞。`tests/mutation.sh` 在临时源码副本中移除 copy_to_user 的 COW 解除与 PTE 写权限检查，让内核直接写共享物理页，三方共享测试在父子隔离断言处失败。正式实现拒绝真实只读 VMA，并在写入前解除 COW，相同测试通过。该模拟验证“内核写路径绕过 COW”这一类隔离错误，没有模拟原漏洞的竞态时序。

写时复制的检查需要覆盖用户写缺页和内核写用户缓冲区两条路径。检查页表项后还要维护物理页引用，替换映射后刷新 TLB，使权限判断和最终写入对应同一页。单 hart 内核通过本地中断临界区保护页表项及引用更新；扩展到多核时，需要页表锁、原子引用计数、状态复查和跨核 TLB 同步。

#### 4.7.9 最终提示词

以下为 C 部分整理后的任务规格，与 prompt.md 对应阶段保持一致。

[PROMPT]

在普通 Fork 中使用独立 mm 和页表，共享物理数据页，在首次写入时复制。同时保留立即复制配置作对照。分别检查用户写缺页和内核 copy_to_user 写入，说明两条路径如何保证父子数据隔离。

[RELY]

PTE 软件保留位、VM_WRITE、Page 引用、页表权限、sfence.vma、copy_to_user 和用户地址校验。Trap 入口由 A 维护，进程退出及地址空间销毁由 B 维护。

[GUARANTEE]

提供 cow_handle_store_fault(mm, fault_addr)，成功返回 0，非 COW 或内存不足返回负值。成功后由 Trap 返回原 EPC，重试写指令。

[SPECIFICATION]

Pre-Condition：写入地址位于合法可写 VMA，页表项为用户可读的只读 COW 映射；当前实现面向单 hart、非抢占内核。

Post-Condition：写者获得独占可写映射，其他进程数据不变；真正只读的区域仍拒绝写入。

Cases：父先写、子先写、单引用恢复写权限、多次 Fork、共享页退出、部分复制失败、内存不足及内核 copyout。

Requirements：

- 共享可写页时，父子都清除 W、设置 COW，并维护物理页引用和 TLB。
- 引用大于 1 时先分配并复制，再替换映射；只有一个引用时直接恢复写权限。
- copy_to_user 不能绕过 COW 直接写共享物理页；跨页写入先检查整段目标。
- 分配失败后可以保留合法的单引用 COW 状态，但数据、引用和资源必须一致。
- 比较写前与写后的物理页号、权限、引用和数据；确认成功修复没有推进 EPC。

#### 4.7.10 实现迭代过程

本 Challenge 经过三次迭代。

---

##### 第一次迭代

成员 C 在 copy_range 中实现 COW 共享、在 vmm.c 中实现写缺页修复和 copy_to_user 的 COW 解除，并在隔离环境中验证（02aaf68、c95b4a2）。

**遇到的问题：**

- 问题：Trap 层还没有调用 COW 接口的位置，成员 A 的第 3 条提示词要求接口确定前不添加临时替代函数，Store Page Fault 只能先进入失败路径。

**问题解决策略：**

- 在提示词中写明需要协商的接口名称、参数和返回值，由成员 C 提供正式接口后再接入。

---

##### 第二次迭代

**遇到的问题：**

- 问题：内核通过用户指针写入时也可能在 S 态触发 Store Page Fault，只按 SPP=0 判断会漏掉这种情况。

**问题解决策略：**

- 成员 C 发布 `cow_handle_store_fault` 并说明 S 态写错误的处理要求（2499528）。成员 A 按第 4 条提示词接入：U 态和带 SUM 的 S 态写入都交给该接口，返回 0 时不修改 epc，其余返回值进入失败路径（09aef16）。

---

##### 第三次迭代

**遇到的问题：**

- 问题：隔离测试不经过生产 U/S 栈切换、ecall 和 exec，不能证明 COW 在完整内核中的用户态行为。

**问题解决策略：**

- 新增用户程序 cowproof，在完整内核中通过三阶段 GDB 观察共享、复制、EPC 不变和数据隔离（e3aba00、3fac7ed），并重新执行 make grade。

**最终结果：**

经过 3 次迭代，COW 最终：

- 编译通过
- ✅ 隔离测试 57 项、整合版 cowproof 及 make grade 均通过
- 结果与本模块的接口及验证要求一致

**关键改进点总结：**

1. 在提示词中约定 COW 接口的返回值语义，以及成功后 EPC 不变。
2. 把内核写用户缓冲区纳入 COW 的处理范围。
3. 用完整内核中的用户程序验证 COW，补充隔离测试未覆盖的路径。

---

### 4.8 Challenge 2：用户程序预加载

**负责人：** B 2413507-蒋林瀞

> 说明该用户程序是何时被预先加载到内存中的？与我们常用操作系统的加载有何区别，原因是什么？

#### 4.8.1 加载时机

用户程序先作为 ELF 嵌入内核镜像，随内核进入内存，再由 exec 建立用户地址空间。几个阶段分别如下：

| 阶段 | 发生时间 | 操作 |
| --- | --- | --- |
| 编译链接 | 构建用户程序时 | 按 tools/user.ld 生成独立 ELF，入口为 0x800020 |
| 嵌入内核 | 链接内核时 | 使用 `--format=binary` 把用户 ELF 的原始字节放入内核数据段 |
| 加载到内存 | 系统启动时 | QEMU 将 ucore.img 放到物理地址 0x80200000，内嵌 ELF 一同进入内存 |
| 建立地址空间 | 执行 exec 时 | load_icode 解析 PT_LOAD，分配页面、复制段内容、清零 BSS，并建立用户栈 |

表12 用户程序的加载阶段

用户程序在系统启动、内核镜像被加载时就已进入物理内存，比任何进程的创建都早，这就是“预先加载”。exec 只是从内存中的这份副本再复制一次。

链接器根据文件路径生成三个符号，路径中的非字母数字字符替换为下划线：

```text
ffffffffc025e740 D _binary_obj___user_hello_out_start
ffffffffc02684c0 D _binary_obj___user_hello_out_end
0000000000009d80 A _binary_obj___user_hello_out_size
```

start 处的内容是 ELF 魔数 `7f 45 4c 46`。size 是绝对符号，符号的值就是文件字节数 0x9d80，因此 KERNEL_EXECVE 宏把它声明为数组，取地址后转换为 size_t，连同 start 一起交给 kernel_execve。

#### 4.8.2 与常用操作系统的区别

| 项目 | Lab5 | 常用操作系统 |
| --- | --- | --- |
| 程序来源 | 构建时嵌入内核镜像 | 运行时按路径从文件系统读取 |
| 进入内存的时间 | 系统启动时全部加载 | exec 时按需读取 |
| 段装载 | exec 时分配页面并复制段内容 | 建立文件映射，结合缺页异常按需读入 |
| BSS | 分配物理页并清零 | 建立零初始化映射，写入时才分配 |
| 代码页共享 | 各次装载建立自己的代码页 | 多个进程可以共享页缓存中的代码页 |
| 可运行的程序 | 只有构建时嵌入的程序 | 文件系统中的任意可执行文件 |

表13 用户程序加载方式对比

原因有两点：

1. Lab5 还没有文件系统和磁盘驱动，内核无法按路径读取文件。把 ELF 嵌入内核镜像后，load_icode 只需要一个内存地址和长度。
2. Lab5 没有实现缺页时按需分配和读入页面的机制，只能在 exec 时建立全部映射。

后续实验加入文件系统后，可以从磁盘读取程序，不再需要嵌入内核镜像。

---

## 五、测试与验证

### 5.1 内核编译

执行 make 编译内核和用户程序，链接生成 bin/kernel，再通过 objcopy 生成 bin/ucore.img。

![内核及用户程序编译](images/a-01-build-process.png)

图5-1 内核及用户程序编译

编译返回状态为 0，生成 kernel 和 ucore.img。testbss 中的越界访问语句产生数组越界警告。

![内核镜像生成及编译返回状态](images/a-02-build-result.png)

图5-2 内核编译结果

### 5.2 内核运行结果

执行 make qemu，OpenSBI 启动后从 DTB 读到 128 MiB 物理内存。物理页分配、页表映射、kmalloc、VMA 和虚拟内存检查依次输出成功信息，随后初始化时钟中断并加载 PID 为 2 的 exit 用户程序。

![内核初始化与用户进程创建](images/a-03-qemu-start.png)

图5-3 内核初始化与用户进程创建

父进程创建 PID 为 3 的子进程，调用 wait 等待子进程退出。输出 `waitpid 3 ok.` 和 `exit pass.`，init 回收全部用户进程。运行前和回收后的空闲页数均为 31586，输出 `init check memory pass.`，最后进入 initproc 的结束路径。

![用户进程退出及内存回收](images/a-04-qemu-ending.png)

图5-4 用户进程退出及内存回收

在 GDB 中运行 hello，系统调用返回后继续执行，hello 输出问候文字和 PID，再以退出码 0 进入 do_exit。用户进程回收后，空闲页数恢复为 31586。

![hello 输出及内存回收](images/a-07-hello-result.png)

图5-5 hello 输出及内存回收

### 5.3 评分结果

执行官方 make grade，13 项测试的结果检查和输出检查均为 OK，总分为 130/130，退出码为 0。

![Lab5 官方评分结果](images/a-06-grade-result.png)

图5-6 Lab5 官方评分结果

hello、yield、exit 和 forktest 分别验证了输出、调度、退出及进程复制，pgdir 验证了页表输出，spin 验证了时钟调度，faultread 和 faultreadkernel 验证了非法访存进程的终止。

### 5.4 专项测试

官方测试程序无法覆盖非法 ELF、内存不足和等待中被 kill 等路径，成员 B、C 另外编写了专项测试，测试代码分别位于 `code/tools/member-b/` 和 `code/tools/member-c/`。

| 测试 | 内容 | 结果 |
| --- | --- | --- |
| 成员 B 内核态测试 | 13 种畸形 ELF；参数为空；剩余 0～300 个空闲页时装载失败回收；装载后的 mm、trapframe、段权限、BSS 和用户栈；已有 mm 时从用户内存 exec；wait、kill、孤儿进程移交和空闲页守恒 | 68 项通过 |
| 成员 B 用户态测试 b_cowlife | fork 后数据隔离；退出码写入 COW 栈页；重复等待与非法状态指针；wait(any)；父进程先退出；等待中被 kill；exec 失败后原映像不变 | 21 项通过 |
| 成员 C 隔离测试 | 普通 Fork 与 COW 的页号、权限、引用计数、失败回滚、print_pgdir | COW 配置 57 项、立即复制配置 13 项通过 |
| 成员 C 变异测试 | 删除 copy_to_user 的 COW 检查后，父子隔离断言失败 | 符合预期 |

表14 专项测试结果

成员 B 的测试结束时输出 `init_main: free pages 31553 before user_main, 31553 after reaping.`，全部进程回收后空闲页数与创建 user_main 前相同。

---

## 六、实验总结与收获

### 实验小结

在 Lab4 的内核线程基础上加入用户进程，需要把程序装载、异常入口、系统调用和进程生命周期连接起来。加载 ELF 后先建立用户地址空间，再填写入口和用户栈，通过 sret 进入用户态。用户程序发起系统调用后，内核保存现场、执行服务，再恢复到原程序继续运行。

进程退出后，地址空间、物理页和 PCB 分别按照引用关系回收。Fork 采用 COW 共享物理页，写入时再建立独立副本。运行 exit、hello 和官方评分程序，可以观察进程创建、执行、退出和回收的完整过程。

### 对操作系统的理解

**1. 本实验的重要知识点及对应的 OS 原理**

| 本实验知识点 | 对应的 OS 原理 | 含义及二者关系 | 差异 |
| --- | --- | --- | --- |
| ecall、ebreak、sret | 特权级切换 | 用户请求或内核 exec 进入 Trap，通过异常返回恢复执行 | 原理中常用 int、syscall 指令；本实验第一次进入用户态借用 ebreak 构造 Trap |
| 系统调用分发表 | 内核服务接口 | 以调用号选择函数，通过寄存器传递参数和返回值 | 本实验只有 9 个系统调用，用 a0 传调用号，与 Linux 用 a7 不同 |
| ELF、PT_LOAD、BSS | 可执行文件装载 | 建立段映射，复制文件数据并清零剩余内存 | 本实验从内核镜像复制，常用系统从文件系统按需读入 |
| mm、VMA、Sv39 | 进程地址空间 | 记录合法地址范围并建立独立用户映射 | 本实验没有 brk、mmap 等动态扩展地址空间的接口 |
| fork、copy_thread | 进程创建 | 复制现场，父子分别返回子 PID 和 0 | 本实验没有 vfork、clone 线程等变体的用户接口 |
| CLONE_VM、mm_count | 地址空间共享 | 共享整个 mm，最后一个使用者释放地址空间 | 本实验只在内核线程中使用 CLONE_VM |
| PTE_COW、Page 引用 | 写时复制 | 延迟物理页复制，写缺页后恢复独占写权限 | 本实验为单 hart，不需要跨核 TLB 同步 |
| need_resched | 抢占式调度 | 时钟中断标记重新调度，返回用户态前选择进程 | 本实验按链表顺序轮转，没有优先级和时间片计算 |
| PROC_ZOMBIE、wait | 进程退出及回收 | 子进程记录退出码，父进程释放 PCB 和内核栈 | 原理中还有 SIGCHLD 等异步通知，本实验只靠 wait 睡眠和唤醒 |
| PF_EXITING | 进程终止 | 标记退出请求，唤醒可中断等待的目标进程 | 原理中的信号可以被捕获或忽略，本实验的 kill 只能终止进程 |
| copy_to_user | 用户地址访问 | 检查目标权限，解除 COW 再写入用户数据 | 本实验通过 SUM 位直接访问用户页，没有缺页时的异常修复表 |

表15 操作系统原理知识点对照

**2. OS 原理中重要但本实验没有对应的知识点**

- 按需分页与页缓存：exec 时只建立映射，访问时再从文件读入页面，多个进程共享只读代码页。
- 文件系统：按路径查找和读取可执行文件，本实验的程序在构建时嵌入内核。
- 动态链接与共享库：运行时加载共享库并解析符号。
- 信号机制：进程之间的异步通知、信号处理函数和默认动作。
- 多核同步：页表锁、原子引用计数、跨核 TLB 刷新和每核运行队列。
- 调度算法：优先级、时间片、多级反馈队列和公平调度。

### AI 协作开发的经验

1. 编写前先对照结构体、寄存器约定和函数声明，减少不同版本接口混用的问题。
2. 三人分工时约定清楚 Trap、进程管理和内存管理的调用关系，再分别编写对应模块。
3. 结合源码、QEMU 输出和 GDB 寄存器读数检查生成代码，再根据实际结果修改。
4. AI 生成的代码在编译通过后仍可能有运行时错误，例如内联汇编中寄存器变量被函数调用覆盖，需要在 QEMU 中实际运行才能发现。
5. 测试失败时先设计实验区分原因，例如用两轮运行区分页面泄漏和分配器缓存，再修改提示词，不直接放宽断言。

### C 部分复验（2026-11-30）

补齐本人 Lab5 实验标记，并统一本报告与 prompt.md 中 C 部分的技术要求记录。使用现有工具链重新运行官方评分，结果 130/130；C 的 COW 模块测试 57 项、立即复制测试 13 项均通过。真实用户态 cowproof 与 GDB 联调再次通过：写前共享页，处理异常后子页独立、EPC 不变，重试写入后父数据仍为 0x44、子数据为 0x55，退出后的内存检查通过。模块测试使用的替代环境与完整内核联调仍分别列明，不把整理后的提示词称为逐字原始记录。
