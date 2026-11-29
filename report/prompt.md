# Lab6 提示词记录

## 成员 A 2412096-王麒萱

### 阶段 0：迁移内存管理代码

[PROMPT]

检查当前主仓库内容我负责 Lab6 成员 A 的开发任务。请检查当前仓库及 Lab2～Lab5 实验分支中已有的内存管理实现，将相关代码迁移至 Lab6 的 `kern/mm/default_pmm.c`、`kern/mm/pmm.c` 和 `kern/mm/vmm.c` 中标有 lab2、lab4、lab5 的对应位置。严格以 Lab6 官方源码为基础，核对数据结构、函数签名和接口差异，仅补齐所需代码，保留原有注释、逻辑及官方测试函数。如果前序实验缺少相关实现，参考之前的实验手册和 Prompt 补齐。不得修改其他成员负责的文件。完成后检查代码差异，尝试编译，说明迁移的函数及验证结果；如果因其他成员的代码尚未完成而无法编译，记录具体原因即可，不要越权修改。整理好后push到主仓库分支lab6

[RELY]

使用本组前序实验的物理页管理、Sv39 页表和虚拟地址空间实现。

以 kern/mm/default_pmm.c、kern/mm/pmm.c、kern/mm/vmm.c 及对应头文件中的当前声明为准。

使用 Page、mm_struct、vma_struct、pte_t、pde_t、链表接口、物理页引用计数及 TLB 刷新接口。

核对 Sv39 三级页表索引、PTE 权限和 RSW 软件保留位，保持当前内核的地址布局。

[GUARANTEE]

补齐三个内存管理文件中 lab2、lab4、lab5 标记对应的实现。

物理页分配采用 First Fit，支持空闲块拆分、释放和相邻块合并。

正确完成页表查找、映射建立和撤销、映射复制、页表回收及 VMA/mm 管理。

保留当前函数签名、官方注释和检测函数，修改范围限于三个内存管理文件。

[SPECIFICATION]

物理页分配和回收

Pre-Condition：

待管理的物理页范围有效，空闲链表及页属性符合当前框架约定。

Post-Condition：

空闲块按地址顺序保存，分配后正确拆分剩余块，释放后合并相邻块，nr_free 与实际空闲页数一致。

Cases：

精确匹配、拆分分配、分配失败、连续释放、同时与前后相邻块合并。

页表映射和地址空间管理

Pre-Condition：

物理页分配器已经初始化，当前页表及用户地址范围有效。

Post-Condition：

按 Sv39 层级查找或建立页表，正确设置权限、维护引用计数并刷新 TLB。

普通 fork 使用独立物理页复制数据，显式共享路径增加对应引用；复制 mm 时建立 VMA 及其映射。

Requirements：

复制失败时回收已申请资源；保留官方内存检查、进程创建和地址空间回收的调用关系。

Validation：

检查差异并编译，运行现有 check_alloc_page、check_pgdir、check_boot_pgdir、check_vma_struct 和 check_vmm 检查。

### 阶段 1：实现 FIFO 调度算法

[PROMPT]

任务：在 code/kern/schedule/ 下新增 fifo_sched.c，实现 Challenge 1 中的 FIFO 调度算法。采用非抢占式调度策略，按照进程进入就绪队列的先后顺序分配 CPU，当前进程不会因为时间片耗尽而被抢占。

操作要求：直接在项目中编写代码，复用 Lab6 已有的调度框架和链表结构，不修改公共接口、进程结构体及其他成员负责的文件。

输出要求：完成 FIFO 调度类及其全部接口，保留必要的代码注释，代码风格与官方源码一致。

[RELY]

使用 sched.h 中的运行队列结构：

```text
struct run_queue
{
    list_entry_t run_list;
    unsigned int proc_num;
    int max_time_slice;
    skew_heap_entry_t *lab6_run_pool;
};
```

使用 proc.h 中 struct proc_struct 的相关字段：

```text
volatile bool need_resched;
struct run_queue *rq;
list_entry_t run_link;
int time_slice;
```

使用 libs/list.h 提供的 list_init、list_add_before、list_del_init、list_empty、list_next 函数，以及 proc.h 中的 le2proc 宏。调度类接口遵循 sched.h 中的 struct sched_class 定义。

[GUARANTEE]

必须实现以下函数及调度类：

```text
static void FIFO_init(struct run_queue *rq);
static void FIFO_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void FIFO_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *FIFO_pick_next(struct run_queue *rq);
static void FIFO_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class fifo_sched_class;
```

允许添加必要的 static 辅助函数，不改变现有公共接口和数据结构。

[SPECIFICATION]

FIFO_init

Pre-Condition:

运行队列已分配，尚未初始化。

Post-Condition:

初始化空链表，进程数量置零，未使用的斜堆指针置空。

FIFO_enqueue

Pre-Condition:

运行队列已初始化，目标进程尚未入队。

Post-Condition:

将进程加入队尾，更新进程所属运行队列及队列中的进程数量，保持已有进程的排列顺序。

FIFO_dequeue

Pre-Condition:

目标进程位于指定运行队列中。

Post-Condition:

将目标进程移出队列，重新初始化其链表节点，队列进程数量减一。进程所属队列字段的处理遵循现有调度框架约定。

FIFO_pick_next

Pre-Condition:

运行队列已初始化。

Post-Condition:

Case 1:

队列为空，返回 NULL。

Case 2:

队列非空，返回最早进入队列的进程。

Requirements:

只选择进程，不执行出队操作。

FIFO_proc_tick

Pre-Condition:

当前进程正在运行。

Post-Condition:

时钟节拍不触发时间片抢占，保留已有的重新调度标记。

Requirements:

当前进程主动让出 CPU、阻塞或退出后，由现有调度框架重新选择进程。

fifo_sched_class

Post-Condition:

调度类名称为 FIFO，正确绑定上述五个函数，能够通过现有调度框架接入。

本次只实现 FIFO 调度模块，算法切换及公共接口注册交由成员 C 完成。暂不进行完整测试、commit 或 push。

### 阶段 2：实现非抢占式 SJF 调度算法

[PROMPT]

任务：在 code/kern/schedule/ 下新增 sjf_sched.c，实现 Challenge 1 中的非抢占式 SJF 调度算法。由于内核无法提前知道进程下一次需要运行多久，我打算通过时钟节拍统计实际运行时间，利用指数平均法估计下一次 CPU Burst，优先选择预计运行时间最短的进程。估计值相同时按照入队顺序调度。

操作要求：直接在项目中编写代码，复用现有调度框架和链表结构。保留已经完成的 FIFO 和内存管理代码，不修改公共接口、进程结构体及其他成员负责的文件。

输出要求：完成 SJF 调度类、运行队列管理及 CPU Burst 估计机制，保持代码简洁，必要的设计说明写在代码注释中。

[RELY]

使用 sched.h 中的运行队列结构：

```text
struct run_queue
{
    list_entry_t run_list;
    unsigned int proc_num;
    int max_time_slice;
    skew_heap_entry_t *lab6_run_pool;
};
```

使用 proc.h 中 struct proc_struct 的相关字段：

```text
volatile bool need_resched;
struct run_queue *rq;
list_entry_t run_link;
int time_slice;
uint32_t lab6_stride;
```

SJF 与 Stride 分别在不同的内核运行中使用。SJF 可以复用 time_slice 记录本次 CPU Burst 的节拍数，复用 lab6_stride 保存预计 CPU Burst 长度，避免修改进程结构体。依赖 alloc_proc 将这两个字段初始化为零，不支持运行期间动态切换调度算法。

使用 libs/list.h 提供的链表操作接口及 proc.h 中的 le2proc 宏。

CPU Burst 采用指数平均法估计，历史估计值与本次实际运行时间的权重均为 0.5，使用整数运算，初始估计值取 MAX_TIME_SLICE。

[GUARANTEE]

必须实现以下函数及调度类：

```text
static void SJF_init(struct run_queue *rq);
static void SJF_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void SJF_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *SJF_pick_next(struct run_queue *rq);
static void SJF_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class sjf_sched_class;
```

允许添加用于 CPU Burst 估计的 static 辅助函数。

[SPECIFICATION]

SJF_init

Pre-Condition:

运行队列已分配，尚未初始化。

Post-Condition:

初始化空链表，进程数量置零，未使用的斜堆指针置空。

SJF_enqueue

Pre-Condition:

运行队列已初始化，目标进程尚未入队。

Post-Condition:

更新进程下一次 CPU Burst 的估计值，清零本次运行时间统计，将进程加入队尾，更新队列归属及进程数量。

Case 1:

进程首次入队，使用 MAX_TIME_SLICE 作为初始估计值。

Case 2:

进程已有运行记录，根据历史估计值和本次实际运行时间更新估计值。

Case 3:

进程本次运行未跨越时钟节拍，保留原有估计值，避免将估计时间降为零。

Requirements:

估计值始终为正，整数计算不得发生溢出。

SJF_dequeue

Pre-Condition:

目标进程位于指定运行队列中。

Post-Condition:

将目标进程移出队列，重新初始化链表节点，队列进程数量减一。保留进程的 CPU Burst 估计信息，队列归属字段遵循现有调度框架约定。

SJF_pick_next

Pre-Condition:

运行队列已初始化。

Post-Condition:

Case 1:

队列为空，返回 NULL。

Case 2:

队列非空，遍历就绪队列，返回预计 CPU Burst 最短的进程。

Case 3:

多个进程的预计 CPU Burst 相同，选择最早入队的进程。

Requirements:

只选择进程，不执行出队操作，不改变队列顺序。

SJF_proc_tick

Pre-Condition:

当前进程正在运行。

Post-Condition:

累计当前进程实际占用 CPU 的时钟节拍数，不触发时间片抢占，不清除已有的重新调度标记。

Requirements:

运行时间计数不得发生整数溢出。当前进程主动让出 CPU、阻塞或退出后，由现有调度框架重新选择进程。

sjf_sched_class

Post-Condition:

调度类名称为 SJF，正确绑定上述五个函数，能够通过现有 sched_class 接口接入调度框架。

本次只实现 SJF 调度模块，算法注册及切换交由成员 C 完成。完成后进行 RISC-V 单文件编译和代码差异检查，不进行全量测试，暂不 commit 或 push。

### 阶段 3：FIFO 和 SJF 专项测试

[PROMPT]

任务：为已经实现的 FIFO 和 SJF 调度算法编写专项测试，验证运行队列管理、进程选择、非抢占式调度及 SJF 的 CPU Burst 估计是否正确。

操作要求：在 code/tests/fifo_sjf/ 下编写独立测试程序，直接调用已经实现的调度类接口，使用实际源码进行测试，不重新实现调度算法，不依赖其他成员尚未完成的代码。

输出要求：测试程序应简洁，能够直接输出各项测试的实际结果。每项测试给出预期结果和实际结果。

[RELY]

使用 fifo_sched.c 中的 fifo_sched_class 和 sjf_sched.c 中的 sjf_sched_class。

通过 struct sched_class 提供的五个接口进行测试：

init

enqueue

dequeue

pick_next

proc_tick

使用 sched.h、proc.h 和 libs/list.h 中已有的数据结构及链表操作。

SJF 使用 time_slice 统计运行节拍，使用 lab6_stride 保存 CPU Burst 估计值。初始估计值为 MAX_TIME_SLICE，后续采用权重各为 0.5 的指数平均法，整数结果向下取整。

[GUARANTEE]

新增一个独立测试程序，至少包含以下测试函数：

```text
static void test_fifo(void);
static void test_sjf(void);
```

提供统一的测试入口及运行方法，确保测试失败能够通过退出码反映。

[SPECIFICATION]

test_fifo

Pre-Condition:

初始化运行队列和测试进程，各进程尚未入队。

Post-Condition:

验证 FIFO 的运行队列管理及非抢占式调度行为。

Case 1:

空队列选择进程，预期返回 NULL。

Case 2:

按照 A、B、C 的顺序入队，依次选择并移除进程，预期调度顺序为 A、B、C，进程数量正确变化。

Case 3:

对当前进程连续调用时钟节拍处理函数，预期不会触发时间片抢占，也不会清除已有的重新调度标记。

test_sjf

Pre-Condition:

初始化运行队列和测试进程，CPU Burst 统计字段初始为零。

Post-Condition:

验证 SJF 的进程选择、运行时间统计及估计机制。

Case 1:

空队列选择进程，预期返回 NULL。

Case 2:

三个进程的预计运行时间分别为 8、2、5，按照上述顺序入队，预期调度顺序对应 2、5、8。

Case 3:

多个进程的预计运行时间相同，预期按照入队顺序选择。

Case 4:

进程初始估计值为 5，实际运行 3 个时钟节拍，再次入队后预期估计值为 4，本次运行时间统计清零。

Case 5:

进程本次运行未跨越时钟节拍，预期保留原有估计值。

Case 6:

连续处理时钟节拍，预期正确累计运行时间，不触发时间片抢占，达到计数上限后不发生溢出。

Requirements:

测试必须调用实际 FIFO 和 SJF 调度类，不使用模拟实现替代待测算法。允许对无关的内核环境依赖进行最小化隔离。

实际运行测试并记录结果。若发现算法实现错误，仅修复本人负责的调度文件。不修改其他成员负责的文件，不修改官方评分脚本，不执行全量 make grade，不额外生成回滚脚本或重复进行哈希验证。暂不 commit 或 push。

## 成员 B 2413507-蒋林瀞

### 阶段 0：仓库检查与前序实验迁移规划

[PROMPT]

任务：检查当前 Git 仓库、官方 Lab6 源码和队友开发进度，确定成员 B 所需恢复的前序功能、接口依赖及可能出现的集成问题。

操作要求：先分析现有代码及历史实现，不直接覆盖文件，不重复实现队友已经完成的功能。

输出要求：给出实际开发基线、缺失函数清单、前序代码迁移方案、模块依赖及测试计划，并继续执行后续阶段。

[RELY]

* 本地官方 lab6.zip 和 lab6.md。
* Lab2、Lab3、Lab4、Lab5 指导书及已完成的历史代码。
* origin/lab6、origin/lab5、origin/lab4、origin/lab3、origin/lab2。
* AGENTS.md 和三人分工细则。
* git status、git fetch、git log、git diff、git show、git branch。

[GUARANTEE]

完成以下工作：

1. 确定并同步成员 B 的开发分支。
2. 确定官方 Lab6 框架与已有队友代码之间的差异。
3. 确定本人负责文件中的缺失函数及恢复来源。
4. 确定 COW、进程调度框架及共享接口的兼容性。
5. 确定后续独立测试和集成测试方式。

[SPECIFICATION]

仓库基线检查

Pre-Condition：

* 已获得本地工作区访问权限。
* 仓库可能已有队友提交或本人历史修改。

Post-Condition：

* 工作分支基于正确的 Lab6 公共基线。
* 队友已完成的代码和未提交修改均得到保护。
* 记录实际使用的 Lab5、Lab6 基线 Commit。

Case 1：若 lab6-member-b 尚不存在，则基于最新 origin/lab6 创建。

Case 2：若 lab6-member-b 已存在，则检查本地与远程历史以及公共分支的新进展，安全地同步必要变更，不改写已有历史。

前序实验迁移分析

Pre-Condition：

* 官方 Lab6 明确依赖 Lab2、Lab3、Lab4、Lab5。
* Lab6 已引入新的 PCB 字段、调度器接口及系统调用。

Post-Condition：

* 明确每个缺失功能的来源、依赖及适配方式。
* 区分本人需要恢复的代码和成员 A、C 负责的代码。

Requirements：

* 优先参考已完成的 Lab5 实现，仅在必要时回溯 Lab2–Lab4。
* 按函数及功能迁移前序代码，不直接 git merge origin/lab5，不整体覆盖 Lab6 文件。
* 检查 Lab5 中的 COW 实现是否与当前 Lab6 内存管理模块兼容。
* 若 COW 依赖尚未恢复，则采用完整、正确的普通 fork 复制语义，不引入不完整的 COW 实现，并记录与成员 A 的接口依赖。
* 检查 trapentry.S、switch.S 等前序底层实现是否已经完整；若存在不属于本人文件范围的缺失，记录并协调，不盲目覆盖。
* 检查成员 A 的 FIFO、SJF 测试及算法对 PCB 初始字段的要求。

阶段完成后，若未产生实际文件修改，不创建空 Commit。

### 阶段 1：恢复前序进程管理及系统调用功能

[PROMPT]

任务：补全 code/kern/process/proc.c、code/kern/trap/trap.c 和 code/kern/syscall/syscall.c 中缺失的前序实验实现，使 Lab6 具备完整的进程生命周期管理与用户态系统调用能力。

操作要求：以已完成的 Lab5 代码为主要参考，在保留 Lab6 新增功能的基础上进行迁移和适配。调度字段及定时器更新在下一阶段完成。

输出要求：直接修改实际文件，恢复必要函数，并检查编译及接口兼容性。

[RELY]

* origin/lab5 中已实现的 proc.c、proc.h、trap.c、syscall.c。
* struct proc_struct、struct context、struct trapframe、struct mm_struct。
* current、idleproc、initproc、proc_list、hash_list、nr_process。
* setup_kstack、put_kstack、setup_pgdir、put_pgdir、get_pid、set_links、remove_links、hash_proc、unhash_proc。
* kmalloc、kfree、mm_create、mm_destroy、dup_mmap、exit_mmap、user_mem_check、copy_from_user、copy_to_user。
* wakeup_proc、schedule、switch_to、local_intr_save、local_intr_restore。
* SSTATUS_SPP、SSTATUS_SPIE、SSTATUS_SIE、SATP_MODE_SV39。
* libs/unistd.h、user/libs/syscall.c 和 Lab6 已提供的系统调用表。

具体函数声明、结构体字段和宏定义以当前工程真实源码为准。

[GUARANTEE]

恢复并检查以下函数，包括当前框架实际缺失的相关辅助函数：

```text
static struct proc_struct *alloc_proc(void);
void proc_init(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
static void copy_thread(struct proc_struct *proc, uintptr_t stack,
                        struct trapframe *tf);
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);

static int load_icode(unsigned char *binary, size_t size);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);
static int user_main(void *arg);
static int init_main(void *arg);

int do_exit(int error_code);
int do_wait(int pid, int *code_store);
int do_yield(void);
int do_kill(int pid);

void cpu_idle(void);
void proc_run(struct proc_struct *proc);

void exception_handler(struct trapframe *tf);
void syscall(void);
```

恢复 sys_exit、sys_fork、sys_wait、sys_exec、sys_yield、sys_kill、sys_getpid、sys_putc、sys_pgdir 等系统调用处理函数。

若框架已经提供其中某个函数，只检查并完成必要适配，不重复定义。

[SPECIFICATION]

进程创建与上下文管理

Pre-Condition：

* 内存管理和进程管理所需基础接口已存在，或具有明确的待集成依赖。
* 内核栈、页表和 Trap frame 的布局遵循当前 RISC-V 64 位框架。

Post-Condition：

* alloc_proc 正确完成原有 PCB 字段初始化。
* proc_init 正确创建 idleproc、initproc 并设置 current。
* do_fork 正确分配 PCB、内核栈、PID、地址空间及执行上下文，建立进程关系并唤醒新进程。
* copy_thread 正确构造首次运行所需的 Trap frame 和 context。
* proc_run 正确切换 current、地址空间和执行上下文。

Case 1：普通用户进程 fork 后，父进程得到子进程 PID，子进程得到返回值 0，双方具有正确的独立执行上下文及地址空间语义。

Case 2：对于内核线程或共享地址空间的情况，正确处理 mm 引用计数及共享语义。

Case 3：资源分配失败或创建过程失败时，释放已分配资源，不遗留无效 PCB、链表节点、PID 或内核栈。

Requirements：

* 保留正确的进程登记、唤醒顺序及临界区保护。
* 不将 Lab4 的简单 copy_mm 占位逻辑错误恢复至 Lab6。
* 不使用不适用于 Sv39 的旧式页表切换实现。
* 不复制 Lab5 中已经被 Lab6 框架替换的调度策略。

用户程序加载与进程退出

Pre-Condition：

* ELF 加载、用户地址空间及 Trap 返回所需接口可用。

Post-Condition：

* load_icode 正确加载 ELF 段、建立用户栈及 Trap frame。
* do_execve 正确替换进程映像。
* kernel_execve、user_main、init_main 形成正确的首个用户进程启动链路。
* do_exit、do_wait、do_yield、do_kill 形成完整的进程控制与回收闭环。

Case 1：正常退出时，正确处理地址空间、进程状态、父进程唤醒及子进程重新托管。

Case 2：父进程等待尚未退出的子进程时，正确睡眠并在适当时机被唤醒。

Case 3：回收僵尸进程时，正确返回退出状态并释放 PCB、内核栈等资源。

Case 4：非法 PID、非法用户指针、无子进程及重复 kill 等情况按照原有接口语义处理。

Requirements：

* 不能让正在运行的进程提前释放自身仍在使用的内核栈。
* 保证 idleproc、initproc 的特殊语义。
* 保留 Lab5 的用户指针安全检查。
* COW 相关路径必须与内存管理实现保持一致，禁止仅恢复部分 COW 接口。

异常处理与系统调用

Pre-Condition：

* Trap frame、系统调用编号及用户态封装遵循当前 Lab6 定义。

Post-Condition：

* exception_handler 正确识别并分发用户态系统调用以及其他需要处理的异常。
* syscall 正确提取系统调用编号和参数，进行合法性检查，并将返回值写回约定寄存器。
* 原有系统调用及 Lab6 新增系统调用能够共存。

Requirements：

* 保留 Lab6 已提供的 sys_gettime、sys_lab6_set_priority 及对应系统调用表项。
* 根据当前 syscall 表计算有效编号范围，不能沿用 Lab5 的固定编号上界。
* 不重复定义 syscalls 数组或 NUM_SYSCALLS。
* 正确处理 ecall 的 epc 更新。
* 保留当前 Lab6 的 Trap 返回和重新调度路径。
* 不引入 Lab3 的定时关机逻辑。
* 若普通用户进程使用非 COW 复制，应采用与之匹配的异常处理及用户内存访问语义。

阶段验证

检查目标文件能否通过编译，并检查进程创建、加载、退出、等待及系统调用链路。

若因成员 C 的 schedule 或其他未完成模块无法链接、启动，明确记录缺失符号及原因，完成本人可独立进行的编译和代码验证，不越权补写队友模块。

阶段完成后提交：

`lab6: restore member B process management prerequisites`

### 阶段 2：更新 PCB 初始化与时钟中断

[PROMPT]

任务：完成 Lab6 功能模块一的任务一和任务二，在前序进程管理及中断处理基础上，使 PCB 和时钟节拍支持新的调度框架。

操作要求：修改 code/kern/process/proc.c 和 code/kern/trap/trap.c 中对应 Lab6 标记位置，保留已有进程管理及异常处理逻辑。

输出要求：完成实际代码修改，验证初始化状态和时钟驱动行为。

[RELY]

* struct proc_struct 中的 rq、run_link、time_slice、lab6_run_pool、lab6_stride、lab6_priority、need_resched。
* list_init、skew_heap_init。
* struct run_queue、struct sched_class。
* IRQ_S_TIMER、clock_set_next_event、ticks、current。
* sched_class_proc_tick、trap、schedule。
* Lab6 已提供的 lab6_set_priority。
* 成员 A 的 SJF 对 time_slice 和 lab6_stride 初值的约定。

[GUARANTEE]

```text
static struct proc_struct *alloc_proc(void);
void interrupt_handler(struct trapframe *tf);
```

保留并检查：

```text
void lab6_set_priority(uint32_t priority);
```

[SPECIFICATION]

alloc_proc

Pre-Condition：

* 已完成前序实验所需的 PCB 初始化逻辑。
* 新进程尚未加入就绪队列。

Post-Condition：

* 原有 PCB 字段保持正确初始化。
* rq 初始为空指针。
* run_link 初始化为独立的空链表节点。
* time_slice 初始为 0。
* lab6_run_pool 初始化为合法的空斜堆节点。
* lab6_stride 初始为 0。
* lab6_priority 初始化为合法默认优先级 1。

Case 1：PCB 分配成功时，所有旧字段和新调度字段均具有确定初值。

Case 2：PCB 分配失败时，返回 NULL，不访问无效内存。

Requirements：

* 不在 alloc_proc 中提前将进程加入运行队列。
* 保持成员 A 的 SJF 算法依赖的零值初始化语义。
* 不破坏 Stride 相关字段及其布局。

interrupt_handler

Pre-Condition：

* Trap 入口已完成上下文保存。
* 调度框架在正常时钟中断工作阶段已经完成初始化。
* current 在早期启动阶段可能为空。

Post-Condition：

* 每次 S 模式时钟中断正确设置下一次时钟事件。
* 每次有效时钟中断使 ticks 增加一次。
* current 有效时，每个时钟节拍调用一次 sched_class_proc_tick(current)。
* 具体调度算法负责时间片及重新调度标记的更新。
* 其他中断原因的处理行为保持正确。

Case 1：current 为空时，只完成时钟维护及必要计数，不调用需要有效进程的调度接口。

Case 2：current 为普通进程时，通过统一调度接口转交节拍，不在 interrupt_handler 中直接实现 RR、Stride 或 CFS。

Case 3：current 为 idleproc 时，遵循调度框架已有的 idle 特殊处理。

Requirements：

* 不再使用 Lab3 的固定次数关机机制。
* 不依赖每 100 ticks 才设置 need_resched 的旧逻辑。
* 不直接在 IRQ_S_TIMER 分支中执行 schedule。
* 保持现有 trap() 对用户态返回时重新调度的处理。
* 不修改异步时钟中断对应的 epc。
* 检查已有 print_ticks 和 DEBUG_GRADE 的行为，避免旧的调试终止机制干扰持续调度或官方测试。

保留官方 Lab6 标记，将本人完成的两个 YOUR CODE 替换为 2413507。

阶段完成后提交：

`feat(lab6): initialize scheduling fields and enable timer-driven scheduling`

### 阶段 3：实现 RR 时间片轮转调度算法

[PROMPT]

任务：在 code/kern/schedule/default_sched.c 中实现完整的 Round Robin 调度类，完成官方 Lab6 功能模块二。

操作要求：基于现有 struct sched_class、struct run_queue 和 struct proc_struct 实现算法，不修改通用调度框架或官方测试。

输出要求：实现五项调度接口及 default_sched_class，完成必要的编译和基础行为检查。

[RELY]

* struct sched_class：name、init、enqueue、dequeue、pick_next、proc_tick。
* struct run_queue：run_list、proc_num、max_time_slice、lab6_run_pool。
* struct proc_struct：rq、run_link、time_slice、need_resched、state。
* MAX_TIME_SLICE，当前官方定义为 5。
* list_init、list_add_before、list_del_init、list_next、list_empty、le2proc、assert。
* sched.c 中的调度类调用流程。
* tools/test_lab6.c 中的官方 RR 测试。
* 成员 A 已实现的 FIFO 和 SJF 队列约定。

[GUARANTEE]

```text
static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);

struct sched_class default_sched_class;
```

[SPECIFICATION]

RR_init

Pre-Condition：

* rq 指向有效的运行队列对象，尚未初始化或处于允许重新初始化的空队列状态。

Post-Condition：

* run_list 为空链表。
* proc_num 为 0。
* max_time_slice 被初始化为合法值。
* 对零初始化的独立运行队列，max_time_slice 必须等于 MAX_TIME_SLICE。
* 不使用的斜堆根节点处于确定的空状态。

Requirements：

* 与 sched_init 和官方独立测试兼容。
* 不破坏框架中明确配置的合法时间片参数。

RR_enqueue

Pre-Condition：

* proc 是允许加入就绪队列的进程。
* proc 当前不在运行队列中。
* rq 已正确初始化。

Post-Condition：

* proc 被插入运行队列尾部。
* proc->rq 指向当前队列。
* proc_num 增加 1。
* 原有队列顺序保持不变。

Case 1：进程剩余时间片为 0、负数或超过最大时间片时，将其调整为有效的完整时间片。

Case 2：进程具有合法剩余时间片时，保留该剩余时间片。

Requirements：

* 防止重复入队导致链表损坏。
* 不随意清除进程的 need_resched。
* 不将 idleproc 作为普通就绪进程处理。

RR_dequeue

Pre-Condition：

* proc 确实位于指定运行队列。
* proc_num 大于 0。

Post-Condition：

* proc 从运行队列中移除。
* run_link 恢复为独立节点。
* proc_num 减少 1。
* 其他进程的相对顺序不变。

Requirements：

* 对非法重复出队、错误队列等情况采用符合现有框架的断言或防护机制。
* rq 字段的处理应与通用调度框架及其他调度类约定一致。当前 FIFO、SJF 实现将其保留为最后所属队列，使用 run_link 判断实际链表成员资格。
* 不错误地重置剩余时间片。

RR_pick_next

Pre-Condition：

* rq 已完成初始化。

Post-Condition：

* 不修改运行队列结构和进程计数。

Case 1：队列非空时，返回队首进程。

Case 2：队列为空时，返回 NULL。

Requirements：

* 选择与出队应相互独立，由通用调度框架负责后续 dequeue。

RR_proc_tick

Pre-Condition：

* proc 为当前需要处理时钟节拍的有效进程。

Post-Condition：

* 正确更新剩余时间片及 need_resched。

Case 1：剩余时间片大于 0 时，每个节拍减少一次。

Case 2：剩余时间片耗尽时，设置 need_resched。

Case 3：剩余时间片已为 0 时，不继续减为负数，并确保重新调度需求能够生效。

Requirements：

* 不直接调用 schedule。
* 不修改就绪队列。
* 不清除已有的重新调度标记。

default_sched_class

Post-Condition：

* 五个函数指针均绑定至正确的 RR 实现。
* name 必须为官方测试所要求的 "RR_scheduler"。
* 可通过现有 sched_class 接口独立运行。

阶段验证

检查官方 RR 测试所验证的所有行为，并尽可能通过独立测试验证队列顺序、时间片耗尽和重新入队。

若成员 C 尚未完成 Stride 或统一 schedule，不能据此宣称完整 make grade 已通过，也不要修改官方评分脚本来绕过依赖。

保留官方任务注释，将 YOUR CODE 替换为 2413507。

阶段完成后提交：

`feat(lab6): implement round-robin scheduler`

### 阶段 4：Challenge 2——实现简化版 Linux CFS

[PROMPT]

任务：新增 code/kern/schedule/cfs_sched.c，实现适配当前单核 uCore 调度框架的简化版 Completely Fair Scheduler。

该任务虽然不计入官方成绩，但属于本组约定的完整实验内容。

参考官方指导书中的 CFS 资料及传统 Linux CFS 的核心设计：

https://docs.linuxkernel.org.cn/scheduler/sched-design-CFS.html

操作要求：

* 不移植完整 Linux 调度器。
* 重点实现虚拟运行时间、权重、公平选择、运行时间更新和抢占机制。
* 使用现有 sched_class 接口，保证可以与 RR、Stride、FIFO、SJF 独立运行。
* 允许在 proc.h 中添加必要的 CFS 专用字段，并在 alloc_proc 中完成初始化。
* 不复用 lab6_stride 保存 CFS 虚拟运行时间，避免破坏 Stride 和 SJF。
* 采用适合当前教学内核规模的简单数据结构，不强制引入红黑树。
* 默认采用启动时选择一种算法的模式，不要求运行中热切换。

输出要求：完成 CFS 调度类及必要的 PCB 扩展，向成员 C 提供准确的算法注册和性能测试接口说明。

[RELY]

* struct sched_class、struct run_queue、struct proc_struct。
* list_entry_t 及相关链表操作。
* current、idleproc、need_resched、time_slice。
* lab6_priority、lab6_set_priority。
* MAX_TIME_SLICE。
* uint64_t 等现有整数类型。
* 当前 uCore 单核执行及关中断临界区约定。
* 成员 C 负责的统一调度算法选择机制。

[GUARANTEE]

新增以下接口：

```text
static void CFS_init(struct run_queue *rq);
static void CFS_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void CFS_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *CFS_pick_next(struct run_queue *rq);
static void CFS_proc_tick(struct run_queue *rq, struct proc_struct *proc);

struct sched_class cfs_sched_class;
```

必要时新增 CFS 专用 PCB 字段、内部权重计算、虚拟运行时间更新等辅助函数。

同时更新 alloc_proc，使所有 CFS 新增字段具有明确初值。

[SPECIFICATION]

CFS 核心行为

Pre-Condition：

* 当前运行环境为单核 uCore。
* 任一普通进程在同一时刻最多属于一个就绪队列。
* 运行进程与等待调度的就绪进程由统一调度框架管理。

Post-Condition：

* 每个进程拥有独立的虚拟运行时间 vruntime。
* 实际运行时间越长，vruntime 相应增加。
* 权重越大，相同实际运行时间对应的 vruntime 增量越小。
* 长期竞争 CPU 的进程按照权重获得大致成比例的 CPU 时间。
* 当就绪队列为空时，返回 NULL，由框架处理 idleproc。

Requirements：

* 使用整数或定点运算，不在内核中引入浮点运算。
* 优先使用足够宽的无符号整数保存 vruntime。
* 对权重为 0、极端权重、计算精度丢失和整数溢出制定明确的处理策略。
* 允许将当前 lab6_priority 映射为 CFS 权重，不需要引入完整 Linux nice 值映射表。
* 相同权重下应具有近似公平的 CPU 时间分配。
* 明确本实现是简化的传统 CFS，不声称与现代 Linux 调度器完全等价。

CFS_init

Post-Condition：

* 建立空运行队列。
* 初始化进程计数及 CFS 所需的队列状态。
* 初始化用于控制新进程虚拟运行时间的单调基准 min_vruntime 或等价机制。

Requirements：

* 如果采用模块内部状态而非 run_queue 新字段，必须明确当前只支持一个活动 CFS 运行队列，初始化时正确重置状态。
* 若需要 run_queue 新增字段，提供给成员 C 明确的变更建议，不擅自修改 sched.h。
* 不破坏其他调度类的共享字段。

CFS_enqueue

Pre-Condition：

* 进程未处于就绪队列中。
* CFS 运行队列已完成初始化。

Post-Condition：

* 将进程加入就绪队列。
* 正确维护 rq、run_link 和 proc_num。
* 按照既定规则维护进程的 vruntime。

Case 1：新创建进程不能因初始 vruntime 为 0 而在长期运行的系统中获得不合理的 CPU 优势，应根据当前调度基准设置合理初值。

Case 2：已经运行过的进程重新入队时，保留其有效运行时间历史，不能每次入队都重置 vruntime。

Case 3：睡眠进程重新唤醒时，应限制其过度落后于当前虚拟时间基准所带来的优势，避免无限制的补偿运行。

Requirements：

* 明确最小虚拟运行时间基准的更新规则。
* 考虑当前运行进程不在就绪队列中的情况。
* 不因入队操作而破坏公平性或造成重复入队。

CFS_dequeue

Post-Condition：

* 正确移除指定进程。
* 同步维护链表、队列归属约定和 proc_num。
* 保留进程的累计运行时间及 vruntime。

CFS_pick_next

Case 1：运行队列为空时返回 NULL。

Case 2：运行队列非空时选择 vruntime 最小的进程。

Case 3：多个进程具有相同 vruntime 时，采用稳定、可解释的决胜规则，例如保持入队先后顺序。

Requirements：

* 选择操作不得直接将进程出队。
* 明确所用数据结构及选择操作的时间复杂度。
* 允许采用链表扫描，但后续报告需说明与经典 CFS 红黑树设计的差异。

CFS_proc_tick

Pre-Condition：

* proc 为当前正在运行的普通进程。
* 由统一调度框架传递时钟节拍。

Post-Condition：

* 每个有效时钟节拍只统计一次实际运行时间。
* 根据当前进程权重增加 vruntime。
* 正确维护单调虚拟时间基准。
* 在达到合理的抢占条件时设置 need_resched。

Case 1：存在其他就绪进程时，根据虚拟运行时间差异、最小运行粒度或合理的最大连续运行时间触发重新调度。

Case 2：没有其他就绪进程时，不进行不必要的频繁抢占。

Case 3：优先级或权重发生变化时，后续运行时间按照更新后的合法权重进行计算，不错误地重置历史 vruntime。

Requirements：

* 保证公平性，不允许某个进程因整数除法得到永久为零的 vruntime 增量。
* 防止连续运行时间及虚拟运行时间计算发生错误溢出。
* 在实现中说明数值处理和抢占阈值的设计依据。
* 不直接在时钟节拍函数中执行上下文切换。
* 不依赖大量调试输出实现调度统计。

对外集成

导出 cfs_sched_class，并记录以下信息供成员 C 使用：

* 调度类符号及名称。
* 所需头文件及 PCB 字段。
* 权重来源和优先级映射。
* 运行时间统计的单位。
* 调度参数及其默认值。
* 所需的统一算法选择声明。
* 测试入口和性能评估注意事项。

不自行修改成员 C 负责的统一算法选择机制。

阶段完成后提交：

`feat(lab6): implement simplified CFS scheduler`

### 阶段 5：进程管理、RR 和 CFS 专项测试

[PROMPT]

任务：在 code/tests/rr_cfs/ 下新增独立测试程序及运行脚本，验证前面各阶段实现的正确性、边界情况及调度公平性。

测试设计与调度算法实现分离。测试必须实际调用前面实现的函数或调度类接口，不能重新实现一套测试专用调度算法代替真实代码。

操作要求：

* 优先复用成员 A 的独立测试组织方式。
* 阅读 code/tests/fifo_sjf/ 中的测试框架，尽量减少重复基础设施。
* 在不修改官方测试和构建配置的前提下，建立可重复执行的专项测试入口。
* 需要内核启动的测试可采用独立临时测试构建或由成员 C 提供的统一运行入口。
* 如果完整内核测试受队友进度限制，先完成独立测试，并准确记录暂未执行的集成测试。

输出要求：提供实际测试代码、运行方法、断言、测试结果及必要日志。

[RELY]

* default_sched_class、cfs_sched_class。
* struct proc_struct、struct run_queue、MAX_TIME_SLICE。
* tools/test_lab6.c、tools/grade.sh、tools/inject.py。
* 成员 A 的 tests/fifo_sjf/ 测试组织方式。
* user/priority.c。
* 当前工程的 make、make qemu、make grade 及适用的 GDB 调试方式。

[GUARANTEE]

新增以下测试功能：

* RR 队列与时间片专项测试。
* CFS 虚拟运行时间、权重与公平性专项测试。
* PCB 初始化和进程管理回归测试方案及可执行测试。
* 时钟驱动调度验证。
* 可重复执行的测试入口和真实结果记录。
* 向成员 C 提供性能评估接口及数据解释。

[SPECIFICATION]

RR 专项测试

至少覆盖以下场景：

1. 空运行队列初始化及空队列选择。
2. 单进程入队、选择、出队。
3. 多进程按照入队顺序轮转。
4. proc_num 与实际链表节点数一致。
5. 时间片为零时入队后的重新分配。
6. 合法剩余时间片得到保留。
7. 非法时间片得到正确调整。
8. 时间片从 1 减少到 0 时触发 need_resched。
9. 时间片耗尽后不会继续减少为负数。
10. 进程重新入队后的轮转顺序。
11. 重复入队、重复出队及错误队列的防护行为。
12. 不同最大时间片对轮转频率和调度行为的影响。

每项测试均明确输入状态、预期状态和实际状态。

CFS 专项测试

至少覆盖以下场景：

1. 空队列、单进程及多进程。
2. 相同 vruntime 时的稳定选择行为。
3. 最小 vruntime 进程的选择。
4. 运行时间统计和 vruntime 增量计算。
5. 相同权重进程的长期公平性。
6. 不同权重进程的 CPU 时间分配比例，例如 1:2、1:2:4。
7. 新进程加入长期运行系统后的初始 vruntime。
8. 睡眠及重新唤醒后的公平性。
9. 进程出队和重新入队后运行历史的保留。
10. 零权重、极端权重、整数溢出和精度边界。
11. 抢占条件及 need_resched 的设置。
12. 没有其他就绪进程时避免不必要的抢占。

对于公平性测试：

* 使用确定、可重复的负载和足够长的运行周期。
* 记录各进程权重、实际获得的运行 ticks、理论 CPU 份额及实际 CPU 份额。
* 在测试前设定合理误差范围，并解释启动阶段和调度粒度带来的偏差。
* 不得根据测试失败结果任意放宽容差以宣称通过。
* 区分模拟时钟节拍测试与真实 QEMU 用户进程运行结果。

进程管理回归测试

至少检查：

* 新 PCB 原有字段及六个 Lab6 调度字段的初始化。
* fork 的父子返回值语义。
* 用户进程正常启动、退出、wait 和资源回收。
* yield、kill 与调度状态的正确衔接。
* Lab6 新增 gettime 和 setpriority 系统调用。
* 用户态异常处理及非法访问的安全性。
* 内存检查结果及是否存在异常资源泄漏。

根据实际可用的内核测试入口选择适当的测试方式。

时钟中断与抢占测试

验证：

* ticks 持续递增。
* 每次时钟中断正确触发调度类的节拍处理。
* RR 时间片耗尽后通过已有调度路径完成进程切换。
* CFS 在没有主动 yield 的 CPU 密集型任务之间能够进行抢占。
* 不存在旧 Lab3 定时关机或周期性强制重新调度对实验结果的干扰。

测试真实性

Requirements：

* 不修改官方 tools/test_lab6.c、tools/grade.sh、tools/inject.py。
* 不在正式内核中遗留只为测试服务的硬编码逻辑。
* 不伪造 PASS、运行日志、截图或性能数据。
* 专项测试记录实际使用的算法、命令、结果和环境。
* 测试失败时保留真实错误，分析原因并修复，不删除失败用例以获得通过。
* 专项测试通过不等价于完整内核集成测试通过。
* 如使用宿主机测试框架，必须调用真实调度实现，并明确它无法覆盖 RISC-V Trap 和上下文切换等行为。

阶段完成后提交：

`test(lab6): add process and RR CFS regression tests`

### 阶段 6：集成验证、问题修复及实验报告素材收集

[PROMPT]

任务：对成员 B 的全部功能进行最终检查，结合执行时的最新队友进度进行必要的集成验证，收集实验报告和答辩所需素材。

操作要求：检查全部改动、测试及 Git 历史。只修复属于本人负责范围的问题，不代替成员 A 或成员 C 完成其任务。

输出要求：提供真实验收结果、修改文件清单、Commit 清单、测试记录、接口交接说明和未解决问题。

[RELY]

* 前面各阶段完成的全部代码。
* 最新 origin/lab6 及队友已完成的实现。
* 官方 Lab6 指导书和实验报告模板。
* make、make qemu、make grade。
* Git diff、Git log 及实际测试输出。

[GUARANTEE]

完成以下工作：

1. 成员 B 全部代码审查。
2. 独立测试及可执行的完整集成测试。
3. 官方注释及学号检查。
4. 实验报告素材收集。
5. RR、CFS 对外接口交接。
6. Git 提交检查及个人分支 Push。

[SPECIFICATION]

最终代码检查

Post-Condition：

* 本人负责的前序功能及 Lab6 新功能全部实现。
* 不存在本人应补全但仍未完成的官方任务位置。
* 不存在无关的文件修改和重复定义。
* 原有进程管理及系统调用行为保持正确。
* RR、CFS 能够通过统一调度接口接入。
* SJF、FIFO、Stride 所依赖的共享 PCB 字段未被破坏。

集成测试

Case 1：若成员 A、C 的必要模块已完成，则在安全同步队友代码后，执行实际适用的 make clean、make、make qemu 和 make grade。

检查官方 priority 用户程序、RR 测试、Stride 测试、内存管理自检和用户进程退出结果。

分别验证 RR、CFS 在成员 C 提供的统一算法选择机制下的运行行为。

Case 2：若队友模块尚未完成，则完成本人可执行的编译和独立测试，记录完整集成测试被阻塞的具体原因及所需接口。

Requirements：

* 官方 make grade 同时依赖 RR 和 Stride，不将成员 C 的未完成任务作为成员 B 算法实现错误处理。
* 官方评分脚本使用 /tmp/lab6_grade，避免多个 make grade 实例并发冲突。
* 检查官方测试所要求的真实输出，不凭空假定评分分数。
* 区分预期的实验结束信息和真正的内核 panic、断言失败或死循环。
* QEMU 测试使用合理的退出或超时管理，不遗留后台进程。
* 若出现实际 Bug，修复后重新运行相关测试并单独提交具有描述性的 Commit。

实验报告素材收集

本阶段不生成 report.md 或 prompt.md，但应保留以下真实资料：

开发过程

* 实际使用的 AI 编程工具和底层模型（能确认时记录）。
* 本次各阶段使用的原始提示词及后续真实迭代提示词。
* 每个功能模块的修改文件、函数、核心设计和对应 Commit。
* 实际出现的编译错误、运行错误、原因分析及修复过程。
* 若未出现某类错误，如实记录，不编造迭代过程。

官方功能模块一

为后续与成员 C 共同完成六项理解题收集源码证据：

1. struct sched_class 各函数指针的作用与调用时机。
2. Lab5 与 Lab6 调度队列及数据结构的差异；若 Lab5 没有对应 run_queue 结构，明确说明。
3. sched_init、wakeup_proc、schedule 的实现及变化。
4. 从 kern_init 到调度器初始化完成的过程。
5. 从时钟中断到 proc_tick、need_resched、schedule、proc_run、switch_to 的调用关系，收集后续绘制流程图所需的信息。
6. 添加新调度算法及切换算法所需的接口和代码位置。

官方功能模块二：RR

收集后续回答以下问题所需的材料：

* Lab5 和 Lab6 中至少一个实现发生变化的函数及具体差异。
* RR 五项调度接口的实现方式。
* 关键链表操作与边界情况处理。
* QEMU 中实际观察到的调度现象。
* make grade 的真实输出。
* RR 的优缺点及时间片大小对性能的影响。
* 如何扩展支持优先级的 RR。
* 当前实现为何不具备完整多核调度能力，以及多核扩展需要的同步和负载均衡机制。

Challenge 2：CFS

收集以下内容：

* 虚拟运行时间和权重的计算公式。
* 新进程、睡眠进程和运行进程的 vruntime 更新规则。
* 最小 vruntime 选择及抢占机制。
* 不同权重下的理论与实际 CPU 时间比例。
* 公平性测试数据。
* 简化版 CFS 与经典 Linux CFS 的实现差异。
* 当前数据结构的时间复杂度、局限性和改进方向。

测试证据

保存实际执行的：

* 编译及运行命令。
* 独立测试输出。
* QEMU 运行结果。
* make grade 输出（如果已具备完整运行条件）。
* RR 时间片及轮转顺序验证结果。
* CFS 权重和公平性验证结果。
* 必要的 GDB 调试观察结果。

如果可以获取真实终端截图，可保存至 report/images/，使用清晰的 member_b_ 文件名前缀。

如果当前环境无法截图，保存真实日志并给出后续手动截图所需的完整命令和操作位置。不要生成模拟终端截图冒充实际运行结果。

不覆盖队友已有的截图和报告材料。

Git 最终检查

* 检查 git status、git diff --check 和 git log。
* 确认各阶段已经独立提交。
* 确认所有 Commit 均未添加 AI Co-authored-by trailer。
* 确认未提交无关文件和构建产物。
* 正常 Push 至 origin/lab6-member-b。
* 不擅自合并至 lab6，不修改其他实验分支。
* 本阶段不提前清理公共分支的 README、AGENTS 或其他队友协作材料。

最终小组交付结构遵守助教要求：

```text
lab6 分支
├── code/
└── report/
    ├── report.md
    ├── prompt.md
    └── images/
```

当前阶段仅完成本人负责的代码、测试和素材准备。

## 成员 C 2411788-马传志

### 阶段 0：调度器框架和 Stride

[PROMPT]

你看看lab6的c部分你能完成么，完成的话直接就帮我做完就好

以本次 2026 官方 Lab6 框架为基础，补齐 sched.c 中前序 schedule，完成 default_sched_stride.c 的 //lab6 function3，实现并定义官方要求的全部函数与 stride_sched_class。按三人分工接入 A 的 FIFO/SJF 和 B 的 RR/CFS。保留老师任务标记，将本人负责部分的 YOUR CODE 改为 2411788。不得拿其他 uCore 整体替换框架，不覆盖 A/B 文件。

[RELY]

1. proc.h、sched.h、default_sched.h、skew_heap.h 的真实声明是接口依据。B 已初始化 rq、run_link、time_slice、lab6_run_pool、lab6_stride、lab6_priority，以及 CFS 字段。
2. 只有当前运行进程和 rq 外任务才可以安全修改排序键；运行队列操作由本地中断临界区保护，内核为单 hart。
3. schedule 的 pick_next 调用后立即 dequeue 被选中者。idle 不进入普通队列，睡眠或僵尸不重新排队。
4. 优先级可为 0 或 uint32 最大值；pass 可以跨越 0，但模序的活跃比较范围须在半圈以内。

[GUARANTEE]

```text
void schedule(void);
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class stride_sched_class;
```

- schedule 完成当前任务状态判断、策略选择、移除、runs 更新、上下文切换及中断状态恢复；无候选者时回退 idle。
- Stride 以累计 pass 最小为准，通过官方斜堆维护；parent 指针、rq、proc_num 和移除节点状态一致。
- 零优先级按权重 1，步长不为 0；等 pass 选择可复现；有可解释的回绕语义。
- 每个时钟节拍扣减时间片，耗尽置 need_resched；保持已有请求，不产生负时间片。
- 新任务使用当前虚拟时间，落后的唤醒者不囤积无限信用；CPU 密集且权重稳定时长程份额近似权重比例。
- 同一目录可以用 SCHED=rr/stride/fifo/sjf/cfs 重建并启动，非法选择报错；不提供热切换。

[SPECIFICATION]

- BIG_STRIDE=1<<20；step=max(1,BIG_STRIDE/(priority?priority:1))；较大权重会因整数精度饱和。
- 比较器必须返回斜堆能够识别的 -1/0/1，使用无符号模差判断回绕，等键按 PID。
- 入队时按需补充时间片、插堆并更新归属/计数。出队使用 skew_heap_remove 并清空脱离节点。
- pick_next 对堆根预记 step，然后由 schedule 立即移除，不能把加键后的根留在堆中反复选。
- 真实测试发现首个时间片中 setpriority 导致旧权重预记账偏差后，增加 run_queue 的 stride_running/stride_charge，并在同一运行者重新入队时按新权重校正；增加专门回归检查。
- sched_select.h 仅在编译/启动时选择；Makefile 的配置戳使策略、观测开关或 DEFS 改变后重编译 sched.o。
- 保持官方 RR、Stride 测试不变并执行 make grade；另用 ASan/UBSan 检查队列结构、错误操作、回绕、极值与 7000 次加权调度。

### 阶段 1：定量性能测试

[PROMPT]

编写同一套真实用户态程序，在五种完整内核策略下分别运行 CPU 等量、不同长度、不同权重和长短 Burst 主动 yield 的负载，每种重复三轮。保留所有真实日志和逐进程指标，生成 CSV 与图表。不能用预先填写的数据替代运行，不能把图表称为终端截图。

[RELY]

五种算法及前序内存、进程、Trap 已整合。QEMU 4.1.1 和交叉工具链使用现有安装，不升级环境。运行时不改变算法。所有测试副本放在 mktemp 内，正式 A/B 文件不插桩。

[GUARANTEE]

同一工作负载、编译与模拟器条件下进行真实 fork/exit/wait 与调度。测量定义、单位、观察窗口和边界明确；无缺失值插补，无虚构轮次。输出每进程 CSV、每次运行 CSV、均值与样本标准差、原始日志及独立图片。

[SPECIFICATION]

- 固定循环工作量，不使用“等待也会消耗任务截止时间”的假 CPU 工作。
- BENCH=1 在 C 的调度框架中启用可关闭观测，记录首次就绪、首次选中、退出、就绪等待、CPU 占用区间、时间片与派发次数。
- 四类 × 五策略 × 三次 = 60 个启动，检查每次四个子进程结束、schedbench pass、init check memory pass。
- 比较使用 QEMU 指令计时模式 -icount shift=3；rdtime 按 virt 10 MHz 换算。明确这是虚拟时间，不是主机性能。
- 公平性在第一个工作进程结束时取共同窗口，使用按权重归一化的 Jain；不能用所有相同工作量最终完成后的 CPU 总量伪装权重公平。
- 决策开销仅覆盖选择区间和轻量探针，不能冒称完整页表/寄存器切换开销。
- 官方 priority.c 另在普通时间模式运行，保留 acc 和实际比例。Stride/CFS 的有限样本比例允许事先设定的 25% 误差，不强行修改输出凑整数。
- SJF 使用 A 的历史预测，不赋予它未来作业长度；yield 混合不是实际磁盘 I/O。

### 阶段 2：集成测试和验证

[PROMPT]

补齐阻塞 C 完整编译与测试的接口依赖，并复用队友已提交的检查验证整合后没有破坏已有模块。完成报告中的框架六问、Stride 份额解释和性能结论。

[RELY]

独立模块已经由 A/B 实现。仅对 C 的调度/测试/构建文件工作；发现前序迁移缺少 print_pgdir 时，使用本组 Lab5 的自有实现迁入独立 debug 文件，不改写 A 的 pmm.c。

[GUARANTEE]

官方源码比较和真实测试结果可追溯。B 的静态 alloc_proc 断言只在临时副本中插入；算法选择统一走 SCHED，不依赖旧测试脚本替换某一行源文本。没有未完成实现占位或伪造截图。

[SPECIFICATION]

- 保留 A/B 的独立 Git 提交并以合并方式接入，不强推公共历史。
- 复跑 95 项 FIFO/SJF、121 项 RR/CFS、27 项 Stride 检查。
- RR/Stride/CFS 分别运行 B 的 b_proc 和 b_spin，共 6 次完整系统验证。
- 生成 report/report.md、report/prompt.md、report/images 下的图表与 code/tests/results 下的原始数据。
- 最终推送 lab6-member-c 供小组审阅；公共 lab6 的合并通过 PR 处理，不直接覆盖。
