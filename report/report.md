# 操作系统实验报告

Lab6：进程调度

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| 实验名称 | Lab6：进程调度 |
| 小组成员 | 2411788-马传志、2413507-蒋林瀞、2412096-王麒萱 |
| 完成日期 | 2026.11.29 |

表1 实验基本信息

### 小组分工

| 成员 | 负责的练习/模块 |
| --- | --- |
| A 2412096-王麒萱 | 迁移内存管理代码；Challenge 1 的 FIFO、SJF；FIFO/SJF 专项测试 |
| B 2413507-蒋林瀞 | 迁移进程管理和 Trap 代码；更新 PCB 初始化、时钟中断；RR、CFS；进程和调度专项测试 |
| C 2411788-马传志 | 恢复通用调度流程；Stride；五算法编译选择；集成测试、调度性能分析 |

表2 小组分工

## 一、实验目的

1. 理解就绪队列、调度类和上下文切换之间的关系，掌握调度策略与通用流程的分离方法。
2. 掌握时钟中断驱动的时间片轮转，理解重新调度标志的设置和响应过程。
3. 掌握 Stride 的虚拟进度、权重分配和优先队列，分析整数回绕及边界条件。
4. 实现 FIFO、SJF 和 CFS，比较各类调度策略的响应、等待、周转和 CPU 份额。
5. 使用专项测试和完整内核运行验证调度行为，明确性能指标的测量方法。

## 二、实验环境

| 项目 | 配置 |
| --- | --- |
| 操作系统 | Windows、WSL2 Ubuntu 22.04 |
| 目标架构 | RISC-V 64 位，Sv39 分页，单 hart 运行 |
| 交叉编译器 | riscv64-unknown-elf-gcc 15.1.0；SiFive GCC 10.2.0 |
| 宿主机编译器 | GCC 11.4.0，专项测试启用 AddressSanitizer、UBSan |
| 运行环境 | QEMU 4.1.1 Virt Machine，OpenSBI v0.4 |
| 模拟物理内存 | 128 MiB |
| 编辑器 | VSCode |
| 性能计时 | QEMU 指令计时，shift=3；rdtime 按 10 MHz 换算 |

表3 软件环境

## 三、实验整体逻辑与原理

### 3.1 内核启动流程

启动内核后，先初始化控制台、设备树、物理内存、Trap 和虚拟内存，再建立运行队列，创建 idle、init 及用户进程。这样，首次唤醒进程时就能将它加入就绪队列。

```
kern_init
  -> dtb_init -> pmm_init -> pic_init -> idt_init -> vmm_init
  -> sched_init：选择调度类、初始化运行队列
  -> proc_init：建立 idleproc、initproc
  -> clock_init -> intr_enable -> cpu_idle
  -> schedule -> proc_run -> 用户程序
```

执行用户程序时，可以通过系统调用主动让出 CPU、等待或退出；收到时钟中断则进入节拍处理。是否请求重新调度由具体算法决定，随后统一完成队列操作和进程切换。

### 3.2 实验步骤

1. 补齐物理内存、页表、地址空间和进程管理代码，统一相关结构体和接口。
2. 初始化新增调度字段，将时钟节拍接到统一调度接口，恢复通用调度流程。
3. 编写 RR 和 Stride，分别处理时间片、队列和虚拟进度。
4. 编写非抢占式 FIFO、SJF 以及 CFS，通过编译参数选择算法。
5. 编译内核，运行官方评分、QEMU 和各成员专项测试。
6. 使用统一负载比较五种策略，分析运行结果和统计数据。

### 3.3 就绪队列

管理进程时，用全局进程链表保存所有进程，另用就绪队列组织等待 CPU 的可运行进程。当前运行者已经出队，睡眠、僵尸和 idle 由各自状态及专用路径管理。进入调度流程后，先将仍可运行的当前进程重新入队，再选出并移除下一进程。

| 字段 | 含义 |
| --- | --- |
| run_list、run_link | 运行队列链表及进程节点 |
| proc_num | 等待运行的进程数量 |
| max_time_slice | RR、Stride 使用的最大时间片，默认 5 个节拍 |
| lab6_run_pool | Stride 的斜堆根或进程斜堆节点 |
| rq | 最近所属运行队列；出队后保留该指针 |
| need_resched | 重新调度请求，实际切换由通用流程完成 |

表4 调度字段

采用链表组织就绪进程时，通过 `run_link` 的链接状态判断成员关系。出队后把节点恢复为自环，`rq` 保留最近的队列归属。选择和出队分成两次接口调用，先确定候选者，再将它移出队列。

### 3.4 调度规则

采用时间片轮转时，将新就绪进程放到队尾，从队首选择运行者；每个节拍扣减剩余时间片，耗尽后请求调度。采用 FIFO 则按到达顺序分配 CPU，当前进程持续运行，直到主动让出、阻塞或退出，再选择队首进程。

实现 SJF 时，先估计每个进程下一段 CPU Burst 的长度，再选择预计用时最短的进程。设历史估计为 τ，本次实测节拍为 t，下一次估计取两者平均并向下取整：

```
τ_next = floor((τ + t) / 2)
```

首次入队将估计值设为 5，此后根据实测节拍更新。一次运行短于一个节拍就保留原估计；遇到相同估计值，则按入队先后选择。

为了按权重分配 CPU，给每个进程记录累计虚拟进度 pass，每次选择进度最小者，再增加与权重成反比的步长。用 `lab6_stride` 保存累计 pass，步长按下面的方法计算：

```
BIG_STRIDE = 2^20
weight = priority == 0 ? 1 : priority
step = max(1, floor(BIG_STRIDE / weight))
pass = pass + step
```

在 CFS 中，根据实际运行节拍累计加权虚拟时间，优先选择虚拟时间最小的进程。权重越大，每个节拍增加的虚拟时间越少，长期运行后就能获得更多 CPU 时间。

## 四、实验过程

### 4.1 迁移 Lab2、Lab3、Lab4、Lab5 代码

负责人：A 2412096-王麒萱负责内存管理，B 2413507-蒋林瀞负责进程管理和 Trap。

#### 4.1.1 内存管理

先补齐物理页分配、页表映射和地址空间管理。分配物理页采用 First Fit：将空闲块按地址排列，找到第一个足够大的块并拆分；释放页面时合并相邻空闲块，再通过分配和回收检查验证结果。

| 文件 | 迁移内容 |
| --- | --- |
| kern/mm/default_pmm.c | default_init、default_init_memmap、default_alloc_pages、default_free_pages、default_nr_free_pages |
| kern/mm/pmm.c | 物理页初始化、三级页表查找、映射建立和撤销、映射复制及页表回收 |
| kern/mm/vmm.c | VMA 和 mm 管理、地址空间复制、用户地址合法性判断 |

表5 内存管理迁移内容

建立 Sv39 页表映射后，同步更新物理页引用计数和 TLB。普通 fork 逐页分配并复制；显式共享时复用物理页并增加映射引用。复制地址空间则先复制各个 VMA，再建立对应的页映射，保持父子进程各自的数据内容。

#### 4.1.2 进程管理

补齐 PCB 分配、内核栈、页目录、上下文，以及 fork、exec、exit、wait、yield 和 kill。创建进程时先分配资源，建立父子关系并加入进程链表，最后唤醒入队；分配失败则沿错误路径回收已申请的资源。

加载 ELF 时，分别映射程序段和用户栈，复制文件内容、清零 BSS，再设置用户入口和栈指针。进程退出后释放地址空间，转为僵尸并唤醒等待者，父进程通过 wait 回收 PCB 和内核栈。调度时根据这些状态判断进程是否继续入队。

**成员 B 提示词（阶段 0：仓库检查与前序实验迁移规划）**

````markdown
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
````

**成员 B 提示词（阶段 1：恢复前序进程管理及系统调用功能）**

````markdown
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
````

### 4.2 功能模块一：调度器框架

负责人：B 2413507-蒋林瀞负责 PCB 和时钟更新，C 2411788-马传志负责通用调度流程。

#### 4.2.1 PCB 初始化

分配 PCB 时，设置运行队列指针、链表和斜堆节点、时间片、累计进度及优先级。队列指针和斜堆指针设为空，链表节点设为自环，时间片与累计值设为零，优先级设为 1。SJF 用两个零值表示尚无运行历史，RR 和 Stride 则在首次入队时补充时间片。

```
proc->rq = NULL;
list_init(&(proc->run_link));
proc->time_slice = 0;
skew_heap_init(&(proc->lab6_run_pool));
proc->lab6_stride = 0;
proc->lab6_priority = 1;
```

同时把 CFS 使用的虚拟时间、累计节拍、当前片段节拍和放置标志设为零。建立内核栈、上下文和进程关系后，通过唤醒路径完成首次入队。

#### 4.2.2 时钟中断

收到定时器中断后，先设置下一次时钟事件并增加 ticks，再调用 `sched_class_proc_tick(current)`，由选定算法扣减时间片或累计运行节拍。其余中断仍沿各自的分支处理。

返回用户态前，检查 `need_resched` 并响应调度请求。对于非抢占式的 FIFO 和 SJF，节拍处理保留已有标记，进程通过主动让出、阻塞或退出进入调度。

**成员 B 提示词（阶段 2：更新 PCB 初始化与时钟中断）**

````markdown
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
````

#### 4.2.3 通用调度流程

执行通用调度流程时，先保存并关闭本地中断，清除当前重调度请求，再判断当前进程是否仍可运行。将可运行进程重新入队，通过调度类选出候选者并将其出队；队列为空则选择 idle。增加被选进程的 runs，选中另一进程时完成上下文切换，最后恢复原中断状态。

调度过程的核心代码如下：

```
struct proc_struct *prev = current;
prev->need_resched = 0;
if (prev->state == PROC_RUNNABLE) sched_class_enqueue(prev);
struct proc_struct *next = sched_class_pick_next();
if (next != NULL) sched_class_dequeue(next);
else next = idleproc;
next->runs++;
if (next != prev) proc_run(next);
```

普通就绪进程通过统一接口入队，idle 则走专用路径。唤醒睡眠进程时，先改为可运行状态、清零等待状态，再根据它与当前运行者的关系决定入队。

### 4.3 功能模块二：Round Robin

负责人：B 2413507-蒋林瀞。

#### 4.3.1 运行队列管理

先用双向循环链表保存就绪进程的到达顺序。入队调用 `list_add_before(&rq->run_list, &proc->run_link)`，插入到哨兵之前，即队尾；选择时用 `list_next` 读取队首。出队调用 `list_del_init` 恢复节点自环，减少进程计数，并保留剩余时间片和最近的队列指针。

| 接口 | 具体操作 |
| --- | --- |
| RR_init | 初始化链表和数量，将斜堆根置空，补充无效最大时间片 |
| RR_enqueue | 队尾入队；无效或耗尽的时间片重新分配 |
| RR_dequeue | 验证成员关系，移除节点，更新数量 |
| RR_pick_next | 空队列返回 NULL，否则返回队首指针 |
| RR_proc_tick | 扣减时间片，到零请求调度，保留已有请求 |

表6 RR 的五个接口

#### 4.3.2 时间片处理

对提前阻塞又恢复就绪的进程，保留合法的剩余时间片。入队发现时间片为零、负值或超过上限时，重新赋予最大时间片；节拍处理将计数最低减到零，避免继续减成负值。

```
if (proc->time_slice > 0)
{
    proc->time_slice--;
}
if (proc->time_slice <= 0)
{
    proc->time_slice = 0;
    proc->need_resched = 1;
}
```

最后将五个函数绑定到 `default_sched_class`，名称设为 `RR_scheduler`。专项测试直接调用这张函数表，检查空队列、重复入队、错误队列出队及非法时间片等情况。

**成员 B 提示词（阶段 3：实现 RR 时间片轮转调度算法）**

````markdown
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
````

### 4.4 功能模块三：Stride Scheduling

负责人：C 2411788-马传志。

#### 4.4.1 斜堆管理

组织 Stride 的就绪进程时，复用 PCB 中的斜堆节点。入队调用 `skew_heap_insert` 并更新堆根，出队调用 `skew_heap_remove`，再清空脱离节点的父、左、右指针，同时维护进程计数和 `rq`。

| 接口 | 具体操作 |
| --- | --- |
| proc_stride_comp_f | 按累计 pass 比较，回绕使用模差；相等按 PID |
| stride_init | 初始化空堆、数量、时间片、虚拟基线和预记账状态 |
| stride_enqueue | 校正预记步长，限制陈旧信用，补时间片，插入斜堆 |
| stride_dequeue | 验证成员关系，移除节点并清理，数量减一 |
| stride_pick_next | 返回堆根并增加步长，由框架立即出队 |
| stride_proc_tick | 扣减时间片，耗尽置重调度标记 |

表7 Stride 接口

从斜堆根部即可取得最小累计进度，插入和移除的摊还复杂度为 O(log n)。选中根节点后增加它的累计值，随即移除并合并子堆，恢复堆序后进入下一次调度。

#### 4.4.2 数值边界

比较两个 uint32 累计值时，取无符号差的最高位判断先后，跨过零点仍可维持原有顺序。有效比较的前提是活跃累计值的间距小于 2^31。单次步长上限为 2^20，专项测试检查了最大值附近和零点附近的排序及加法回绕。

```
static int pass_before(uint32_t a, uint32_t b) {
    return a != b && ((a - b) & 0x80000000U) != 0;
}
```

将零优先级当作权重 1，并把最小步长设为 1，保证整数除法截断后仍能推进累计值。超过精度范围的权重会得到相同步长，因此份额精度受步长分辨率影响。新进程从当前基线开始，唤醒时把陈旧进度提升到基线，限制睡眠期间积累的信用。

#### 4.4.3 首次改权记账

第一次派发先按默认权重预记步长，随后在用户态设置优先级时，需要校正这笔记录。因此，在运行队列中保存当前运行者和预记步长，重新入队时撤销旧步长，再按当前权重补记。当前运行者已经出堆，可以修改累计值后再插入。

回归测试中，先选择一次进程，再把权重改为 5，重新入队后得到累计值 209715，与 `BIG_STRIDE/5` 的预期值一致。

### 4.5 Challenge 1：FIFO 和 SJF

负责人：A 2412096-王麒萱。

#### 4.5.1 FIFO

新增独立调度文件，定义 `fifo_sched_class` 并绑定五项接口。初始化空链表、零计数和空堆根，沿用最大时间片配置；入队追加到队尾，出队恢复节点自环并减少计数。选择时返回队首或 NULL，保持原有队列顺序。

处理时钟节拍时，保留 `time_slice` 和 `need_resched` 的原值；主动 yield、阻塞或退出后，再通过通用流程选择下一进程。这样就实现了非抢占式调度。

```
static void
FIFO_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    /* FIFO is non-preemptive: preserve time_slice and need_resched. */
    (void)rq;
    (void)proc;
}
```

#### 4.5.2 SJF

实现运行时间估计时，用 `time_slice` 统计实际节拍，用 `lab6_stride` 保存预计 Burst，沿用现有 PCB 结构。首次入队设置默认估计，有实测节拍才更新平均值，随后清零计数并加入队尾。

计算平均值前先将求和提升到 uint64，避免字段极值相加溢出，代码如下：

```
if (proc->lab6_stride == 0)
{
    proc->lab6_stride = MAX_TIME_SLICE;
}
else if (proc->time_slice > 0)
{
    proc->lab6_stride = (uint32_t)(((uint64_t)proc->lab6_stride +
                                  (uint32_t)proc->time_slice) / 2);
}
proc->time_slice = 0;
```

选择进程时遍历就绪链表，遇到估计值严格更小的进程就替换候选者，相同则保留先到者。选定后保持队列顺序和计数，由框架完成出队并保留估计信息。累计运行节拍达到 INT_MAX 后保持上限，重调度标记沿用原值。

以重新入队作为一次采样的结束，将主动 yield 前的运行计作一个 CPU 执行片段。短于一个节拍的样本保留原估计。由于 SJF 和 Stride 复用了两个字段，选择算法后重新构建并启动内核，使统计从对应的初态开始。

### 4.6 Challenge 2：CFS

负责人：B 2413507-蒋林瀞。

采用虚拟运行时间实现单核 CFS。仍按到达顺序维护就绪链表，选择时遍历最小虚拟时间，相同时保留先到者。每个节拍根据当前权重累计虚拟时间：

```
weight = clamp(priority, 1, 1024)
delta_vruntime = floor(2^20 / weight)
vruntime = vruntime + delta_vruntime
period = max(10, 2 × 可运行进程数)
ideal_slice = max(1, floor(period × 当前权重 / 权重总和))
```

重新入队时保留虚拟时间和累计运行节拍，选中出队准备运行时清零当前片段计数。单个进程就绪时持续运行；存在竞争者时，根据理想时间片和最小运行粒度判断抢占，最小粒度取两个节拍。

根据活跃进程的最小虚拟时间推进队列基线，新进程从这条基线开始。对唤醒进程最多保留半个目标周期的虚拟信用，防止长时间睡眠后连续占用 CPU。将基线保存在算法文件内部的队列状态表中，实验内核使用一个运行队列。

用 uint64 保存虚拟时间，采用有符号模差比较，有效比较间距小于半个计数空间。当前片段节拍达到 UINT32_MAX 后保持上限。由于采用链表扫描，选取和节拍抢占判断的时间复杂度均为 O(n)。

与 Linux 经典 CFS 相比，本实现做了以下简化：

| 方面 | Linux CFS | 本实验简化版 |
| --- | --- | --- |
| 就绪进程组织 | 按 vruntime 排序的红黑树，取最左节点 | 按到达顺序的链表，O(n) 扫描最小值 |
| 权重来源 | nice 值查 prio_to_weight 表 | `lab6_priority` 直接作为权重，截断到 1～1024 |
| 计时单位 | 纳秒级实际运行时间 | 时钟节拍，一个节拍 10 ms |
| 抢占时机 | 节拍检查，另有唤醒抢占和 buddy 机制 | 只在节拍处理时检查，没有唤醒抢占 |
| 新进程放置 | min_vruntime 加 START_DEBIT 等策略 | 放到 min_vruntime 基线 |
| 组调度与多核 | 支持 cgroup 组调度和多核负载均衡 | 单运行队列，不支持组调度和负载均衡 |

表7-1 简化版 CFS 与 Linux CFS 的差异

Linux 6.6 以后已用 EEVDF 取代 CFS，本实现对应传统 CFS 的核心思路：按权重累计虚拟时间，并选择虚拟时间最小的进程。

**成员 B 提示词（阶段 4：Challenge 2——实现简化版 Linux CFS）**

````markdown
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
````

### 4.7 编译选择

负责人：C 2411788-马传志。

将五种调度类接入同一框架，通过编译参数选择，默认运行 Stride；选择 RR 时使用 `default_sched_class`。构建并启动 Stride 的命令如下，运行其余策略时将 SCHED 替换为 rr、fifo、sjf 或 cfs：

```
make build-priority SCHED=stride
make qemu SCHED=stride
```

把 SCHED、BENCH 和 DEFS 写入构建配置戳。修改参数后重新编译调度选择对象，使生成的镜像使用本轮配置。设置 BENCH=1 开启性能观测，普通运行采用关闭状态。通过重新编译和启动，为各算法建立对应的队列及统计初态。

## 五、测试与调试

### 5.1 内核编译

先执行 `make clean` 清理构建产物，再用 `make` 编译内核和用户程序。

```
make clean
make
```

依次编译内核模块和用户程序，RR、Stride、FIFO、SJF 和 CFS 的调度源码均参与构建。

![内核编译前半段](images/lab6-step-01.png)

图5-1 内核编译前半段

随后完成内核链接，生成 `bin/kernel`，再通过 objcopy 得到 `bin/ucore.img`。

![内核链接及镜像生成](images/lab6-step-02.png)

图5-2 内核链接及镜像生成

### 5.2 内核运行结果

#### 5.2.1 内核启动

使用 QEMU 启动默认的 Stride 镜像，查看内存初始化、调度类选择和用户程序执行结果。

```
make qemu
```

从启动输出可以看到，物理页、页表、内核映射、动态分配、VMA 和虚拟内存检查依次成功。进入 `stride_scheduler` 后设置时钟中断，开始执行 priority。此次运行使用 hart 0，平台所列 Max HARTs 表示设备支持的核数。

![QEMU 启动和调度类选择](images/lab6-step-04.png)

图5-3 QEMU 启动和调度类选择

#### 5.2.2 优先级输出

给五个子进程分别设置权重 1 至 5，测得循环计数依次为 180000、332000、432000、608000、772000，终端输出 `sched result: 1 2 2 3 4`。

![Stride 优先级输出](images/lab6-step-05.png)

图5-4 Stride 优先级输出

| 权重 | 循环计数 acc | 相对权重 1 的实测比值 | 终端整数结果 |
| --- | ---: | ---: | ---: |
| 1 | 180000 | 1.000 | 1 |
| 2 | 332000 | 1.844 | 2 |
| 3 | 432000 | 2.400 | 2 |
| 4 | 608000 | 3.378 | 3 |
| 5 | 772000 | 4.289 | 4 |

表8 手动 priority 运行数据

比较五个子进程的计数，可以看到运行量随权重增大，相对权重 1 的比例约为 1:1.844:2.400:3.378:4.289，最大相对偏差为 20%。本轮以约两秒的绝对截止时间采样，创建先后、普通时钟计时波动和输出取整会影响短窗口比例。长期加权检查则更接近理论份额。

结束用户程序后，依次得到 `all user-mode processes have quit.` 和 `init check memory pass.`，表明用户进程退出及内存回收检查已经完成。随后 init 线程返回，沿 `initproc exit.` 路径调用 SBI 关机。

### 5.3 评分结果

运行官方评分命令，检查 RR、Stride 和 priority 的执行结果。

```
make grade
```

评分输出中，RR、Stride 的结果检查和输出检查均为 OK，得到 60/60。随后分别使用专项程序验证 FIFO/SJF、CFS 和性能统计。

![官方评分结果](images/lab6-step-03.png)

图5-5 官方评分结果

### 5.4 FIFO/SJF 专项测试

编写独立测试程序，直接编译 FIFO 和 SJF 源码，通过实际 `sched_class` 接口、PCB 和链表结构驱动调度。

```
bash tests/fifo_sjf/run.sh
```

先检查 FIFO 的空队列、A/B/C 到达顺序、重复选择、中间节点移除、重新入队和计数变化。连续处理时钟节拍后，时间片与已有重调度标记保持原值；依次选择并移除进程，得到 A、B、C 的派发顺序。

![FIFO 专项及 SJF 初始化](images/lab6-step-06.png)

图5-6 FIFO 专项及 SJF 初始化

给三个 SJF 进程设置预计长度 8、2、5，实际依次选择 B、C、A；估计相同时，按 C、A、B 的到达顺序选择，与 PID 大小无关。运行三个节拍后，估计值由 5 更新为 4，零节拍样本保留 4，奇数和向下取整。累计节拍达到 INT_MAX 后保持上限，扩大位宽计算的极值平均与预期一致。共通过 95 项检查，失败数为 0，退出码为 0。

![SJF 选择及数值边界](images/lab6-step-07.png)

图5-7 SJF 选择及数值边界

| 检查内容 | 预期 | 实际 |
| --- | --- | --- |
| FIFO 派发顺序 | ABC | ABC |
| SJF 预计长度 8、2、5 | BCA | BCA |
| SJF 相等估计按到达顺序 | CAB | CAB |
| SJF 历史 5、实测 3 | 4，统计清零 | 4，统计清零 |
| SJF 零节拍 | 保留 4 | 4 |
| SJF 节拍计数上限 | 2147483647 | 2147483647 |

表9 FIFO/SJF 关键结果

先用宿主机专项程序验证队列操作和策略计算，再运行官方评分及 QEMU 集成测试，检查实际的 Trap、调度和上下文切换。

### 5.5 RR/CFS 专项测试

直接链接 RR 和 CFS 源码，运行宿主机专项程序，通过入队、选择、出队和节拍接口检查行为。

```
bash tests/rr_cfs/run_host.sh
```

先比较 RR 初始化、单进程选择、队列计数和时间片处理的预期值与实际值。对零值、负值和过大时间片重新补充，合法剩余时间片保持原值；从 1 递减到 0 时，重调度标记随之置位。

![RR 队列及时间片检查](images/lab6-step-08.png)

图5-8 RR 队列及时间片检查

让相同的三个进程运行 30 个节拍，将时间片分别设为 5、2、1，各进程均占用 10 个节拍，切换次数依次为 6、15、30。缩小时间片提高了轮转频率，同时增加切换次数。对于重复入队等断言用例，在隔离子进程中测得退出码 2，与预期一致。

![RR 轮转轨迹及 CFS 选择](images/lab6-step-09.png)

图5-9 RR 轮转轨迹及 CFS 选择

继续检查 CFS 的权重截断、虚拟时间回绕、计数上限，以及改权后的历史保留。单进程可以持续运行；两个进程竞争时，按权重分配理想片段，并遵守最小运行粒度。长期运行的 1:2:4 配置实际占用 1000、2000、4000 个节拍。

![CFS 数值边界及长期份额](images/lab6-step-10.png)

图5-10 CFS 数值边界及长期份额

将两个进程的权重设为 1:8，分别得到 1000、8000 个运行节拍。新增任务加入后的 300 个节拍中占用 99 个，接近等权预期 100；睡眠任务唤醒后的 90 个节拍中占用 34 个，最长连续运行 9 个节拍，验证了新任务放置和有限睡眠补偿。RR/CFS 共通过 121 项检查，失败数为 0，退出码为 0。

![CFS 唤醒及专项汇总](images/lab6-step-11.png)

图5-11 CFS 唤醒及专项汇总

**成员 B 提示词（阶段 5：进程管理、RR 和 CFS 专项测试）**

````markdown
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
````

### 5.6 Stride 专项测试

运行 Stride 宿主机测试，检查空堆、插入、任意节点移除及父指针维护，再验证时间片、累计值回绕、零优先级、极大优先级、首次改权和长期加权选择。

```
bash tests/stride/run_host.sh
```

累计选择 7000 次后，权重 1:2:4 的派发次数接近 1000:2000:4000，误差在两个配额内，每次选择后的堆结构及计数均通过检查。首次时间片改权得到累计值 209715，与预期一致。Stride 共通过 27 项检查，失败数为 0；三名成员的宿主机专项检查合计 243 项。

![Stride 专项结果](images/lab6-step-12.png)

图5-12 Stride 专项结果

### 5.7 进程集成测试

将测试环境中的 QEMU 路径设为本机安装位置，运行 RR、Stride、CFS 下的进程用例和 CPU 密集型用例。

```
sed -i 's|^export QEMU=.*|export QEMU=/usr/local/bin/qemu-system-riscv64|' tests/stride/env.sh
bash -x tests/benchmark/run_process.sh > process-trace.txt 2>&1
echo $?
```

运行日志中得到以下六组通过结果，脚本退出码为 0。

```
PASS integrated rr b_proc
PASS integrated rr b_spin
PASS integrated stride b_proc
PASS integrated stride b_spin
PASS integrated cfs b_proc
PASS integrated cfs b_spin
```

每轮启动都通过六个调度字段的初始化检查和内存回收检查。运行 b_proc 验证 fork、exec、wait、kill、yield、退出码及用户访问边界，得到 `b_proc: all checks passed`；运行 b_spin 持续计算，验证时钟抢占和 CPU 时间分配，得到 `b_spin: done`。六轮均到达 `init check memory pass.`。

在 QEMU 中切换到 RR 运行官方 priority 程序，五个子进程虽设置了不同优先级，循环计数却接近，分别为 628000、684000、648000、644000、660000，终端输出 `sched result: 1 1 1 1 1`，说明 RR 只按时间片轮转，不区分优先级。运行 b_spin 时，三个从不主动让出的子进程依次在 0、50、100 ms 开始运行，说明时钟中断可以抢占正在计算的进程；权重 1、2、4 的三个子进程计数比为 100:101:101，同样与权重无关。切换到 CFS 后，priority 的计数为 240000、452000、700000、928000、1168000，输出 `sched result: 1 2 3 4 5`，份额随权重增加。

使用 GDB 在 `interrupt_handler` 的时钟分支、`sched_class_proc_tick` 和所选算法的 `proc_tick` 处设置断点计数，运行一段时间后得到如下结果，三处计数一致，说明每个时钟节拍都交给了当前调度类处理：

```
GDB_TICKS ticks=201 sched_class_proc_tick=201 RR_proc_tick=201 idle_ticks=0
GDB_TICKS ticks=201 sched_class_proc_tick=201 CFS_proc_tick=201 idle_ticks=0
```

完整日志保存在 `tests/rr_cfs/results/qemu/` 下。

**成员 B 提示词（阶段 6：集成验证、问题修复及实验报告素材收集）**

````markdown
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
````

### 5.8 定量性能测试

#### 5.8.1 负载设计

分别用五种策略运行四类负载，每组重复三轮，得到 60 次完整 QEMU 启动结果和 240 条工作进程数据。另用普通时钟模式运行五次官方 priority 程序，再通过统计脚本解析原始日志。

批量测试和结果统计使用以下命令。

```
bash tests/benchmark/run_qemu.sh
python3 tests/benchmark/analyze.py
```

| 场景 | 具体负载 | 观察重点 |
| --- | --- | --- |
| 等量 CPU | 四个进程执行相同固定循环量 | 首次响应、轮转、公平性 |
| 长度差异 | 工作量按 12、3、6、1 个固定单元分配 | 长任务先到对等待和周转的影响 |
| 权重差异 | 相同工作量，权重为 1、2、4、8 | 按权重分配的 CPU 份额 |
| 混合 yield | 长短 CPU 执行片段之间主动 yield | 历史预测及主动让出后的排序 |

表10 性能负载

在混合场景中，安排长短 CPU 执行片段交替运行，并主动调用 yield。各组均采用相同的交叉编译环境和单 hart QEMU，设置 `-icount shift=3,align=off,sleep=off`，以按指令推进的虚拟时间比较相同模拟条件下的调度差异。

#### 5.8.2 指标定义

记录每个进程首次就绪、首次选中和结束调度的时刻，分别作为到达、首次响应和完成时间。用首次选中减到达计算响应时间，用完成减到达计算周转时间；等待时间则累加各段处于就绪队列的区间，本次不单独输出阻塞时间指标。

统计 CPU 占用时，从本次被选中计到下次调度，包含部分内核服务和派发记账。比较公平性时，取全部子任务创建至第一个子任务完成的共同窗口，将 CPU 占用区间除以权重得到 x，再计算加权 Jain 指数：

```
x_i = 共同窗口内 CPU 占用区间_i / weight_i
J = (sum(x_i))^2 / (N × sum(x_i^2))
```

计算结果越接近 1，说明该窗口内的 CPU 份额越接近权重比例。选择共同窗口，可以比较所有任务同时竞争 CPU 时的实际分配。

测量决策耗时，取框架记账开始至选取结束的区间，包含入队、选择及轻量观测；寄存器、页表和 TLB 切换位于这个区间之后。对三轮数据分别计算均值和样本标准差，指令计时下的重复结果一致，相关标准差为零。逐进程及逐轮 CSV 保存完整精度。

#### 5.8.3 时间指标

根据 CSV 绘制等待、响应和周转图。比较等量 CPU 负载，采用 CFS 得到较短的平均首次响应；采用 FIFO/SJF 时，后到任务需等待前面的非抢占执行片段。长度差异负载中，每个进程首次估计都取默认值，因此 SJF 按到达顺序运行，结果与 FIFO 接近。

![五算法时间指标](images/lab6-latency.png)

图5-13 五算法时间指标

| 算法 | 等量 CPU 响应 ms | 等量 CPU 周转 ms | 长度差异等待 ms | 混合 yield 等待 ms |
| --- | ---: | ---: | ---: | ---: |
| RR | 71.550 | 614.560 | 178.172 | 430.074 |
| Stride | 71.551 | 614.591 | 178.196 | 430.115 |
| FIFO | 234.918 | 389.239 | 234.917 | 581.584 |
| SJF | 234.920 | 389.242 | 234.918 | 312.285 |
| CFS | 26.532 | 609.006 | 145.702 | 339.292 |

表11 时间指标均值

在等量有限批任务中，FIFO 的平均周转较小，首次响应则更慢。混合 yield 场景中，SJF 的平均等待为 312.285 ms，FIFO 为 581.584 ms。等待和首次响应应分别比较。

#### 5.8.4 份额指标

对比权重差异负载，采用 Stride 和 CFS 得到的归一化 Jain 分别约为 0.991、0.999。采用 RR 时，各进程按等长时间片轮流执行；采用 FIFO/SJF 时，首个非抢占任务持续占用共同窗口内的 CPU，因此这三种策略的加权公平性较低。

![五算法公平性及决策耗时](images/lab6-fairness-cost.png)

图5-14 五算法公平性及决策耗时

| 算法 | 加权 Jain | 加权场景决策 μs | 加权场景切换次数 |
| --- | ---: | ---: | ---: |
| RR | 0.654 | 11.389 | 56.000 |
| Stride | 0.991 | 12.036 | 44.000 |
| FIFO | 0.250 | 7.537 | 8.000 |
| SJF | 0.250 | 7.575 | 8.000 |
| CFS | 0.999 | 11.758 | 87.000 |

表12 加权场景指标均值

从决策耗时来看，采用 FIFO 的选择和记账较简单，在本组小规模负载中耗时较短。使用 CFS 则以更频繁的切换调整响应和份额。SJF 需要遍历链表寻找最小估计值，扩大队列规模会增加扫描工作量。

#### 5.8.5 适用范围

对于等权交互任务，可以用 RR 控制轮转频率和响应时间；对于需要按权重分配 CPU 的持续运行任务，可以采用 Stride，分析份额需考虑整数精度、虚拟进度和采样窗口。若批任务能够接受等待、执行片段较可控，FIFO 的顺序执行方式较简单，但先到的长任务会延长后续任务的等待。

历史运行长度具有参考价值时，采用 SJF 可以降低平均等待，持续到来的短任务可能延长长任务的等待。面对混合任务，使用 CFS 可以兼顾响应和 CPU 份额，链表实现适合本实验的小规模队列。这些比较基于单 hart、固定 CPU 工作量和主动 yield 的实验条件。

### 5.9 调试问题及解决方法

补齐页表诊断函数，并在输出页表项时显示 RSW 软件保留位，随后完成内核链接和镜像生成。

针对第一次派发后设置优先级的情况，在运行队列中记录预记步长，重新入队时按当前权重校正。将权重改为 5 后，回归检查得到 209715，与预期一致。

批量测试时，显式复制 Makefile、kern、libs、user 和 tools，将构建目录与测试结果分开，再按轮次运行。切换算法时使用构建配置戳，参数变化后重新编译调度选择对象，使每轮运行采用指定配置。

迁移进程管理时，第一次编译所用的 shell 没有加载实验环境配置，使用了 GCC 15.1，官方 `kmalloc.c` 中的 `-Wint-conversion` 警告被当作错误。改用课程指定的 SiFive GCC 10.1 后恢复为警告，编译通过。

Lab5 的 fork 使用写时复制，而 Lab6 的地址空间复制采用立即复制，没有 COW 标记和处理函数。因此没有迁移 Lab5 的写时复制缺页路径，用户进程发生非法访问时直接以错误码退出；内核态或 idle、init 出错则 panic，避免反复重试同一条指令。

完成 RR 和 CFS 时，通用 `schedule()` 和 `print_pgdir()` 仍由队友实现，内核链接缺少符号。为了不修改队友文件，在临时副本中用替身函数运行内核测试；队友代码合入后，再用正式实现重新运行官方评分和专项测试。

代码检查中发现 `proc_init` 没有检查 `find_proc` 的返回值，找不到 init 进程时会访问空指针，补充检查并给出明确的 panic 信息。RR/CFS 宿主机测试首次运行即全部通过，为确认测试能发现错误，故意引入 11 种错误实现，例如时间片不减、入队位置错误、vruntime 不累计等，测试均能检测出来。

## 六、思考题

### 6.1 调度器框架

#### 6.1.1 调度类函数指针

通过五个函数指针接入算法：启动时调用 init 建立运行队列，唤醒和重新排队时调用 enqueue，选取下一进程时先调用 pick_next，再调用 dequeue 移除。时钟中断则通过 proc_tick 传递节拍。这样，更换策略后仍可共用进程切换流程。

#### 6.1.2 运行队列差异

前一实验沿全局进程链表寻找可运行进程，本实验改用独立就绪队列，将全部进程管理和就绪选择分开。实现 RR、FIFO、SJF、CFS 时使用链表，实现 Stride 时使用斜堆查找最小累计 pass。每次启动根据所选策略初始化对应结构。

#### 6.1.3 框架函数变化

先选择调度类并初始化队列，再在唤醒流程中完成状态转换和入队。执行调度时，根据当前状态重新排队，通过回调选取并移除候选者。将普通就绪进程入队、idle 回退和睡眠判断集中到通用流程，减少各策略中的重复代码。

#### 6.1.4 初始化顺序

初始化顺序为内存、Trap、调度器和进程管理，之后开启时钟及全局中断。定义 RR 时用 `default_sched_class` 保存静态函数表；启动时将所选类的地址赋给框架指针，再调用 init。默认配置指向 Stride，选择 RR 后改为 `default_sched_class`。

#### 6.1.5 完整调度流程

时钟触发路径如下。主动 yield 直接设置请求，阻塞和退出先改变状态，再进入相同的调度流程。

```
时钟中断
  -> 设置下一次事件 -> ticks++ -> sched_class_proc_tick(current)
  -> 所选策略 proc_tick -> 按策略设置 need_resched
  -> Trap 返回用户态前检查请求
  -> schedule：保存并关闭本地中断，清除当前请求
  -> 当前仍可运行且非 idle：enqueue
  -> pick_next -> 有候选者：dequeue；无候选者：idle
  -> runs++ -> proc_run（运行者发生变化）-> 恢复原中断状态
```

通过 `need_resched` 标记待响应的调度请求，进入 schedule 后清除本次请求并重新选取进程。处理节拍时保留其他来源设置的请求；FIFO/SJF 通过主动让出、阻塞和退出触发选择，idle 则由框架在节拍到来时请求寻找就绪任务。

#### 6.1.6 算法切换

接入一种新策略，先实现五项接口及函数表，再补充声明和编译选择项，继续使用通用 Trap 及上下文切换代码。重建对象并启动新内核后，就能为队列和共享统计字段建立所选算法的初态。

### 6.2 Round Robin

#### 6.2.1 Lab5 函数改动

以 schedule 为例，原先沿全局进程链表扫描 runnable，改动后通过当前调度类的 enqueue、pick_next 和 dequeue 操作独立就绪队列。选择过程由各算法维护的链表顺序或斜堆键值决定，同时更新队列计数及时间片。

#### 6.2.2 接口边界

入队时追加到队尾，保持到达顺序；出队后恢复节点自环，并保留 `rq` 作为最近队列归属。通过节点链接状态和 `rq` 共同判断成员关系。空队列返回 NULL，由框架选择 idle；重复入队、重复出队和错误队列操作触发断言。对合法剩余时间片继续使用，对零值或非法值补满时间片。

#### 6.2.3 时间片影响

给等权就绪任务分配相同时间片，就能实现轮流运行。时间片过大，后到任务等待较久；时间片过小，调度和切换次数增加。专项测试中保持总节拍相同，缩小时间片后各进程份额仍相等，切换频率则随之提高。

RR 的优点是实现简单，选取和入队均为 O(1)，等权进程能轮流获得 CPU，不会饥饿，首次响应时间有上界。缺点是不区分优先级和任务长度，短任务也要与长任务轮流排队，平均周转时间通常比 SJF 长；时间片过小时，切换开销所占比例上升，时间片过大则退化为 FIFO。

#### 6.2.4 优先级轮转设计

扩展优先级 RR 可以采用加权轮转，将 `lab6_priority` 映射为每轮配额，沿用到达顺序，使较大权重获得较长的累计运行时间。把零权重按 1 计算，设置最大配额，并扩大乘法位宽计算时间片。

还需规定唤醒及运行中改权后的剩余配额处理方式。验证时，先用相同权重检查普通轮转顺序，再用多组权重比较长期份额，再用最大权重、零权重和持续唤醒用例检查数值范围及等待时间。

#### 6.2.5 多核支持

本实验采用单 hart，通过关闭本地中断串行访问运行队列。扩展到多核，可以用跨核锁保护共享队列，或采用每核队列；同时约定锁顺序、PCB 运行归属、负载均衡、进程迁移和远程唤醒 IPI，保证同一进程在一个时刻由一个 hart 执行。

### 6.3 Stride Scheduling

#### 6.3.1 调度规则

选择 Stride 的运行者时，从斜堆中取最小累计 pass，再按权重计算步长。零权重按 1 处理，最小步长取 1；累计值采用模差比较，活跃值的比较距离保持在半圈内。专项检查验证了堆结构、计数、错误操作、零点回绕和首次改权记账。

#### 6.3.2 份额比例说明

假设各进程持续可运行、权重 w 固定，并且每次用完等长时间片，调度 n 次后就有 `pass ≈ n × BIG_STRIDE/w`。每次选择最小 pass，会让各进程的虚拟进度保持接近，因此 n/w 近似相同，调度次数随权重分配。运行时间越长，初始差异及末轮剩余配额所占比例越小。

计算步长采用整数除法，会有截断误差，极大权重还会触及最小步长。若各进程用满相同时间片，按调度次数分配即可使 CPU 时间接近权重比例。发生主动 yield、先后到达或改权时，短期比例会变化，延长统计窗口可以减小这些瞬态因素的影响。

### 6.4 Challenge 结果分析

按顺序运行批任务时，FIFO 的队列操作为 O(1)，先到的长任务会造成车队效应。改用 SJF 后，入队和出队仍为 O(1)，选取时则以 O(n) 扫描最短估计。根据历史运行长度估计下一次 CPU Burst，可以减小平均等待，首次默认估计和预测偏差会影响实际排序；相同估计按到达顺序处理，持续的短任务竞争可能延长长任务等待。

比较 CFS 和 Stride，可以看到前者按实际节拍累计加权虚拟时间，后者在派发时预记配额。专项测试验证了 CFS 的长期份额、新进程加入及唤醒补偿。选择策略需要考虑任务特点，并比较响应、等待、CPU 份额和决策耗时。

### 6.5 实验知识点对照

| 本实验知识点 | 对应的 OS 原理 | 含义及实验中的具体形式 |
| --- | --- | --- |
| sched_class 五项回调 | 策略和机制分离 | 使用统一接口接入各调度算法 |
| 唤醒、入队和出队 | 进程状态转换 | 将普通就绪进程加入运行队列 |
| 时钟节拍和 need_resched | 抢占式调度 | 请求重新调度，返回用户态前选择进程 |
| RR 时间片 | 时间片轮转 | 按到达顺序轮流分配 CPU |
| Stride 累计 pass | 比例份额 | 按权重倒数累计虚拟进度 |
| CFS 虚拟运行时间 | 加权公平性 | 按实际运行节拍记账并选择最小虚拟时间 |
| SJF 历史估计 | CPU Burst 预测 | 根据历史估计和实际节拍更新预计长度 |
| 本地中断临界区 | 单核互斥 | 串行维护就绪队列和计数 |
| 共同窗口及虚拟计时 | 性能测量 | 在相同模拟条件下比较调度指标 |

表13 操作系统原理知识点对照

### 6.6 本实验未对应的 OS 原理知识点

1. 多级反馈队列：根据进程行为动态调整优先级和时间片，本实验的调度类各自使用固定规则。
2. 实时调度：EDF、速率单调等算法需要截止时间和可调度性分析，本实验只考虑分时调度。
3. 多处理器调度：处理器亲和性、负载均衡和每核运行队列，本实验只运行单 hart。
4. 优先级反转及优先级继承：涉及锁与调度的交互，本实验没有在调度中处理同步原语。
5. I/O 密集型与 CPU 密集型进程的区分：真实系统依据阻塞行为提升交互进程的响应，本实验负载以 CPU 计算为主。

## 七、实验总结

### 实验小结

我们实现了 RR、Stride、FIFO、SJF 和 CFS，完成了就绪队列管理、时间片处理、运行时间估计和按权重分配 CPU，并通过编译参数选择算法。随后编写专项测试，运行官方评分和 QEMU 用户程序，用统一负载比较性能。通过实现和测试，掌握了调度类接口的调用顺序，学会了维护进程状态、队列计数和运行统计，理解了时间片、历史估计及优先级对调度结果的影响。

### 对操作系统的理解

从 RR 的工作原理分析，缩短时间片后，各进程轮流获得 CPU 的间隔变短，但切换次数随之增加。采用 FIFO 顺序执行时，等量批任务的平均周转时间较短，后到进程却要等待更久才能开始运行。进程的周转时间包含实际运行和等待 CPU 的时间。即使计算量相同，排队顺序和轮转频率的变化仍会影响等待时长，进而改变完成时间。


### 采样口径修正（2026-11-30）

将 bench_enter(next) 移到 bench_dump(prev) 之后，避免上一进程的诊断打印计入下一进程 CPU 区间。重新完成五算法、四类负载、三轮共 60 次运行，并重新生成 CSV、表格及图表。旧现场性能摘要截图保留为修正前的历史证据，不代表本次修正后的数值；当前指标以表11、表12和 tests/results 的新数据为准。等待时间没有单列阻塞时间指标，RR 时间片影响的总结属于原理分析。

修正后再次运行官方评分，结果为 60/60；Stride 宿主机专项测试 27/27 通过。源码及运行日志 SHA256 已随新数据刷新至 provenance.json。复验使用现有 SiFive 10.2 工具链和 QEMU 4.1.1 的显式路径，不修改评分脚本或系统配置。
