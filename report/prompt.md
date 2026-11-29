# Lab6 提示词记录

## 成员 A 2412096-王麒萱

以下为内存管理和三次调度任务记录。内存管理部分以原始请求补充四段式规格；FIFO、SJF 和专项测试保留原提示词内容。

```text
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
2
[PROMPT]
任务：在 code/kern/schedule/ 下新增 fifo_sched.c，实现 Challenge 1 中的 FIFO 调度算法。采用非抢占式调度策略，按照进程进入就绪队列的先后顺序分配 CPU，当前进程不会因为时间片耗尽而被抢占。
操作要求：直接在项目中编写代码，复用 Lab6 已有的调度框架和链表结构，不修改公共接口、进程结构体及其他成员负责的文件。
输出要求：完成 FIFO 调度类及其全部接口，保留必要的代码注释，代码风格与官方源码一致。
[RELY]
使用 sched.h 中的运行队列结构：
struct run_queue
{
    list_entry_t run_list;
    unsigned int proc_num;
    int max_time_slice;
    skew_heap_entry_t *lab6_run_pool;
};
使用 proc.h 中 struct proc_struct 的相关字段：
volatile bool need_resched;
struct run_queue *rq;
list_entry_t run_link;
int time_slice;
使用 libs/list.h 提供的 list_init、list_add_before、list_del_init、list_empty、list_next 函数，以及 proc.h 中的 le2proc 宏。调度类接口遵循 sched.h 中的 struct sched_class 定义。
[GUARANTEE]
必须实现以下函数及调度类：
static void FIFO_init(struct run_queue *rq);
static void FIFO_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void FIFO_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *FIFO_pick_next(struct run_queue *rq);
static void FIFO_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class fifo_sched_class;
允许添加必要的 static 辅助函数，不改变现有公共接口和数据结构。
[SPECIFICATION]
## FIFO_init
Pre-Condition:
运行队列已分配，尚未初始化。
Post-Condition:
初始化空链表，进程数量置零，未使用的斜堆指针置空。
## FIFO_enqueue
Pre-Condition:
运行队列已初始化，目标进程尚未入队。
Post-Condition:
将进程加入队尾，更新进程所属运行队列及队列中的进程数量，保持已有进程的排列顺序。
## FIFO_dequeue
Pre-Condition:
目标进程位于指定运行队列中。
Post-Condition:
将目标进程移出队列，重新初始化其链表节点，队列进程数量减一。进程所属队列字段的处理遵循现有调度框架约定。
## FIFO_pick_next
Pre-Condition:
运行队列已初始化。
Post-Condition:
Case 1:
队列为空，返回 NULL。
Case 2:
队列非空，返回最早进入队列的进程。
Requirements:
只选择进程，不执行出队操作。
## FIFO_proc_tick
Pre-Condition:
当前进程正在运行。
Post-Condition:
时钟节拍不触发时间片抢占，保留已有的重新调度标记。
Requirements:
当前进程主动让出 CPU、阻塞或退出后，由现有调度框架重新选择进程。
## fifo_sched_class
Post-Condition:
调度类名称为 FIFO，正确绑定上述五个函数，能够通过现有调度框架接入。
本次只实现 FIFO 调度模块，算法切换及公共接口注册交由成员 C 完成。暂不进行完整测试、commit 或 push。
3
[PROMPT]
任务：在 code/kern/schedule/ 下新增 sjf_sched.c，实现 Challenge 1 中的非抢占式 SJF 调度算法。由于内核无法提前知道进程下一次需要运行多久，我打算通过时钟节拍统计实际运行时间，利用指数平均法估计下一次 CPU Burst，优先选择预计运行时间最短的进程。估计值相同时按照入队顺序调度。
操作要求：直接在项目中编写代码，复用现有调度框架和链表结构。保留已经完成的 FIFO 和内存管理代码，不修改公共接口、进程结构体及其他成员负责的文件。
输出要求：完成 SJF 调度类、运行队列管理及 CPU Burst 估计机制，保持代码简洁，必要的设计说明写在代码注释中。
[RELY]
使用 sched.h 中的运行队列结构：
struct run_queue
{
    list_entry_t run_list;
    unsigned int proc_num;
    int max_time_slice;
    skew_heap_entry_t *lab6_run_pool;
};
使用 proc.h 中 struct proc_struct 的相关字段：
volatile bool need_resched;
struct run_queue *rq;
list_entry_t run_link;
int time_slice;
uint32_t lab6_stride;
SJF 与 Stride 分别在不同的内核运行中使用。SJF 可以复用 time_slice 记录本次 CPU Burst 的节拍数，复用 lab6_stride 保存预计 CPU Burst 长度，避免修改进程结构体。依赖 alloc_proc 将这两个字段初始化为零，不支持运行期间动态切换调度算法。
使用 libs/list.h 提供的链表操作接口及 proc.h 中的 le2proc 宏。
CPU Burst 采用指数平均法估计，历史估计值与本次实际运行时间的权重均为 0.5，使用整数运算，初始估计值取 MAX_TIME_SLICE。
[GUARANTEE]
必须实现以下函数及调度类：
static void SJF_init(struct run_queue *rq);
static void SJF_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void SJF_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *SJF_pick_next(struct run_queue *rq);
static void SJF_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class sjf_sched_class;
允许添加用于 CPU Burst 估计的 static 辅助函数。
[SPECIFICATION]
## SJF_init
Pre-Condition:
运行队列已分配，尚未初始化。
Post-Condition:
初始化空链表，进程数量置零，未使用的斜堆指针置空。
## SJF_enqueue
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
## SJF_dequeue
Pre-Condition:
目标进程位于指定运行队列中。
Post-Condition:
将目标进程移出队列，重新初始化链表节点，队列进程数量减一。保留进程的 CPU Burst 估计信息，队列归属字段遵循现有调度框架约定。
## SJF_pick_next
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
## SJF_proc_tick
Pre-Condition:
当前进程正在运行。
Post-Condition:
累计当前进程实际占用 CPU 的时钟节拍数，不触发时间片抢占，不清除已有的重新调度标记。
Requirements:
运行时间计数不得发生整数溢出。当前进程主动让出 CPU、阻塞或退出后，由现有调度框架重新选择进程。
## sjf_sched_class
Post-Condition:
调度类名称为 SJF，正确绑定上述五个函数，能够通过现有 sched_class 接口接入调度框架。
本次只实现 SJF 调度模块，算法注册及切换交由成员 C 完成。完成后进行 RISC-V 单文件编译和代码差异检查，不进行全量测试，暂不 commit 或 push。
4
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
static void test_fifo(void);
static void test_sjf(void);
提供统一的测试入口及运行方法，确保测试失败能够通过退出码反映。
[SPECIFICATION]
## test_fifo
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
## test_sjf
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
```

## 成员 B 2413507-蒋林瀞

### 总体任务与约束

以下为根据成员 B 分支代码、专项测试和运行说明整理的四段式任务记录，不是逐字历史对话。

1. 代码范围

负责前序进程管理和 Trap 代码、PCB 调度字段初始化、时钟中断更新、RR 和 CFS 调度算法，以及本人专项测试。

主要文件为 `code/kern/process/proc.c`、`proc.h`、`switch.S`、`code/kern/trap/trap.c`、`trapentry.S`、`code/kern/syscall/syscall.c`、`code/kern/schedule/default_sched.c` 和 `cfs_sched.c`。

保留成员 A 的内存管理、FIFO、SJF 及专项测试。通用调度流程、Stride、算法选择和构建接入由成员 C 负责，涉及公共接口的改动按分工协作。

2. Git 协作规范

开发分支为 lab6-member-b，公共实验分支为 lab6。先检查工作区和远端更新，保留其他成员的提交，使用合并方式接入前置代码，不强制推送或改写公共历史。

保留官方实验标记，在本人完成位置使用学号 2413507，不全文覆盖共享文件，不批量格式化其他成员代码。

3. 环境与测试规范

使用已有 WSL、RISC-V 工具链和 QEMU，环境设置限于当前命令或测试脚本。独立测试调用实际调度源码，不用模拟算法替代。保留官方评分脚本及用户程序，记录真实输出和退出状态。

### 阶段 0：环境检查、源码审计与团队基线同步

[PROMPT]

任务：检查官方 Lab6 框架、Lab2 至 Lab5 的前序实现、当前分支和其他成员进度，明确 B 的修改位置及调用依赖。

操作要求：先读取真实源码、头文件和构建脚本，再列出待补函数。保留 A 的内存管理和独立算法，不修改其他成员负责文件。

输出要求：给出当前基线、函数分工、结构体差异和验证入口。

[RELY]

proc.h、sched.h、trap.h、riscv.h 和 syscall.c 的实际定义；已有内存管理接口；前序进程、Trap 和系统调用实现。

[GUARANTEE]

明确进程字段、Trap 保存布局、系统调用约定、五项 sched_class 接口及各成员文件范围。

[SPECIFICATION]

Pre-Condition：工作区及远端实验分支可读取。

Post-Condition：区分已有实现和待补位置，确认就绪队列使用链表或斜堆，确认 rq、run_link、time_slice、lab6_run_pool、lab6_stride 和 lab6_priority 的类型。

Requirements：保留官方注释和测试；前置实现以本组源码及当前接口为依据，避免混用其他版本布局。

### 阶段 1：迁移进程管理、Trap 和系统调用

[PROMPT]

任务：补齐 proc.c、switch.S、trap.c、trapentry.S 和 syscall.c 中前序实验标记对应的实现，使内核能够创建进程、执行用户程序和完成资源回收。

操作要求：逐个核对函数和字段，保留 Lab6 增加的结构体成员与调用关系；缺少内存接口时记录并交给对应成员协作。

输出要求：说明补齐的函数、用户态执行路径和失败资源回收方式。

[RELY]

proc_struct、context、trapframe、mm_struct、VMA、ELF 程序头；alloc_pages、mm_create、dup_mmap、exit_mmap、user_mem_check 等已有内存接口。

使用 fork、exec、exit、wait、yield 和 kill 的既有系统调用号及用户态寄存器约定。

[GUARANTEE]

补齐 PCB 分配、内核栈、页目录、上下文初始化、进程复制、程序装载、退出等待及调度请求。

支持用户态和内核态的 Trap 保存与恢复，保留其他中断异常处理，完成九个系统调用封装及分发。

[SPECIFICATION]

进程创建

Pre-Condition：内存管理及内核映射已经初始化，父进程状态有效。

Post-Condition：创建 PCB、内核栈和所需地址空间，设置子进程返回现场，建立 PID 和父子关系，再唤醒入队。

Cases：内核线程、普通 fork、共享地址空间、各资源申请阶段失败。

Requirements：失败时按已获得资源清理，登记和链表更新保持一致。

用户程序装载

Pre-Condition：ELF 数据和参数地址经过检查。

Post-Condition：建立程序段及用户栈映射，复制文件数据、清零 BSS，设置入口、用户栈和正确的异常返回状态。

进程退出和等待

Post-Condition：退出后记录状态码并释放地址空间，进入僵尸状态，唤醒等待者；父进程回收 PCB 和内核栈。

Cases：等待已退出子进程、等待仍运行子进程、无匹配子进程、孤儿进程、kill 和主动 yield。

Trap 和系统调用

Post-Condition：U/S 态使用正确的栈和 trapframe，按照真实寄存器约定传递参数及返回值；系统调用返回下一条指令，时钟中断保留被中断指令地址。

Requirements：保留官方测试和接口签名，页表诊断接口通过既有声明调用。

### 阶段 2：更新 PCB 初始化和时钟节拍

[PROMPT]

任务：完成 alloc_proc 中的 Lab6 字段初始化，以及 interrupt_handler 的 IRQ_S_TIMER 更新。

操作要求：保留已完成的进程初始化和其他中断分支，通过统一调度接口传递时钟节拍。

输出要求：列出字段初值和节拍调用路径。

[RELY]

static struct proc_struct *alloc_proc(void);

void interrupt_handler(struct trapframe *tf);

list_init、skew_heap_init、clock_set_next_event、ticks、current 和 sched_class_proc_tick。

[GUARANTEE]

rq 为 NULL，run_link 自环，斜堆节点初始化，time_slice 和 lab6_stride 为 0，lab6_priority 为 1。

CFS 使用的 cfs_vruntime、cfs_sum_exec、cfs_slice_exec 和 cfs_flags 初始为 0。

定时器分支重新设置下一次事件，增加 ticks，在 current 有效时调用 sched_class_proc_tick(current)。

[SPECIFICATION]

Pre-Condition：PCB 分配成功，或处理器进入已建立的时钟中断入口。

Post-Condition：新 PCB 具有确定的调度初态，尚未入队；时钟事件持续触发，由所选调度类处理时间片或运行统计。

Requirements：初始化阶段保留其他字段，时钟分支保持 EPC，进程切换仍由统一调度路径执行。

Validation：通过独立内核检查核对六个基础调度字段，运行实际进程程序观察中断、调度和退出。

### 阶段 3：实现 Round Robin 调度

[PROMPT]

任务：在 default_sched.c 中实现 RR 的全部接口，以队尾入队、队首选择和时间片轮转分配 CPU。

操作要求：复用框架链表、le2proc 和断言，保持公共接口及进程字段含义。

输出要求：完成 default_sched_class，名称为 RR_scheduler，并说明时间片处理。

[RELY]

run_queue 的 run_list、proc_num、max_time_slice 和 lab6_run_pool；proc_struct 的 rq、run_link、time_slice 和 need_resched。

使用 list_init、list_add_before、list_del_init、list_empty、list_next、le2proc 和 MAX_TIME_SLICE。

[GUARANTEE]

static void RR_init(struct run_queue *rq);

static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);

static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);

static struct proc_struct *RR_pick_next(struct run_queue *rq);

static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);

struct sched_class default_sched_class;

[SPECIFICATION]

RR_init

Pre-Condition：运行队列已经分配。

Post-Condition：初始化空链表和零计数，清空堆根；保留正的最大时间片，非法最大值改为 MAX_TIME_SLICE。

RR_enqueue

Pre-Condition：目标节点尚未入队。

Post-Condition：追加到队尾，更新 rq 和 proc_num；保留合法剩余时间片，将零、负值和超上限值补为最大时间片。

RR_dequeue

Pre-Condition：进程属于指定队列且计数有效。

Post-Condition：移除节点并恢复自环，减少计数，保留最近队列指针和剩余时间片。

RR_pick_next

Post-Condition：空队列返回 NULL，非空队列返回队首，选择操作保持队列及计数原值。

RR_proc_tick

Post-Condition：正时间片递减，到零后请求重新调度；零或负值处理为零，保留已有重调度请求。

Cases：空队列、单进程、多个进程、中间节点移除、重新入队、非法时间片、重复入队和错误队列出队。

Validation：按 A/B/C 到达顺序验证轮转，改变最大时间片并比较执行轨迹及切换次数。

### 阶段 4：实现 CFS 调度

[PROMPT]

任务：在 cfs_sched.c 中实现基于加权虚拟运行时间的单核 CFS，复用当前调度类接口和就绪链表。

操作要求：使用 proc.h 中 B 负责的 CFS 字段，队列基线保存在算法内部，保留 A/C 的算法实现。

输出要求：完成 cfs_sched_class，名称为 CFS_scheduler，说明虚拟时间、抢占和唤醒放置规则。

[RELY]

run_queue、sched_class 和链表接口；lab6_priority、cfs_vruntime、cfs_sum_exec、cfs_slice_exec、cfs_flags 及 CFS_F_PLACED。

内核为单 hart，运行进程已出队；框架选取后再调用出队接口。

[GUARANTEE]

实现 CFS_init、CFS_enqueue、CFS_dequeue、CFS_pick_next 和 CFS_proc_tick，并正确绑定调度类。

选择最小虚拟时间，相等时保持到达顺序；每节拍按当前权重累计虚拟时间和运行统计。

[SPECIFICATION]

Pre-Condition：队列完成初始化，目标进程的 CFS 字段具有有效初态或历史。

Post-Condition：入队和出队维护链表、计数和归属，保留累计历史，选择接口保持队列顺序。

权重与记账：将优先级限制在 1 至 1024，零按 1 处理，每节拍增量为 floor(2^20/weight)。使用 uint64 虚拟时间及有符号模差，活跃值比较距离小于半个计数空间。

抢占：目标周期为 max(10,2×可运行进程数)，按权重计算理想时间片，最小运行粒度为两个节拍；单进程持续运行，已有重调度标志保持原值。

新进程与唤醒：新任务放在当前基线，睡眠补偿最多保留半个目标周期；重新入队保留虚拟时间，准备运行时清零片段计数。

数值边界：cfs_slice_exec 达到 UINT32_MAX 后饱和；最大权重仍得到正的虚拟时间增量；运行中改权保留历史。

Cases：空队列、相等和不等虚拟时间、长期等权及加权竞争、新任务加入、长期睡眠后唤醒、回绕和计数上限。

Requirements：内部队列状态支持实验内核的单运行队列，线性扫描选取，保留官方接口和其他算法字段含义。

### 阶段 5：专项测试、进程集成与结果记录

[PROMPT]

任务：为 RR、CFS 及 B 的进程管理实现编写独立专项测试，直接调用生产接口，记录预期值、实际值和退出状态。

操作要求：宿主机测试隔离无关内核依赖；真实 Trap 和进程生命周期通过 QEMU 验证；测试插入的 PCB 断言仅用于临时构建副本。

输出要求：提交测试源码、运行脚本、运行说明和实际结果，保持测试失败对应非零退出状态。

[RELY]

default_sched_class、cfs_sched_class、现有调度字段和链表；QEMU 中实际的 fork、exec、wait、kill、yield 和用户访问检查。

[GUARANTEE]

RR 检查初始化、空队列、计数、到达顺序、时间片合法化、节拍和重新调度标志。

CFS 检查选取、虚拟时间、权重、抢占粒度、长期份额、新任务及睡眠补偿。

提供 b_proc 和 b_spin，验证进程操作、时钟抢占和内存回收。

[SPECIFICATION]

Pre-Condition：测试进程、节点和队列已按真实接口初始化。

Post-Condition：每项输出预期和实际结果，汇总检查数、通过数和失败数，以退出码表达整体结果。

Cases：RR 的 30 节拍轮转和多种最大时间片；CFS 的 1:1:1、1:2、1:2:4 和 1:8 权重；新任务、睡眠唤醒、非法操作和数值边界。

进程集成：在 RR、CFS 下分别运行 b_proc、b_spin，检查六个基础调度字段、用户程序结束标记和 init check memory pass；Stride 的对应运行由 C 的统一入口扩展。

Requirements：调用实际算法源码，保留官方评分程序及断言，不以减少检查或替换算法取得通过结果。

Validation：宿主机 RR/CFS 共 121 项；QEMU 验证进程创建、替换、等待、终止、时钟和退出回收。

### 最终交付要求

提交 B 的源码、独立测试、运行说明和原始结果。通过本组统一接口与其他成员集成，保留各成员的原始 Git 提交和正式评分入口。

## 成员 C 2411788-马传志

以下为成员 C 分支保存的原始任务及四段式整理记录，不是逐字历史对话。

### 调度器框架和 Stride

```text
[PROMPT]
原始用户请求：你看看lab6的c部分你能完成么，完成的话直接就帮我做完就好

实施规格：

以本次 2026 官方 Lab6 框架为基础，补齐 sched.c 中前序 schedule，完成 default_sched_stride.c 的 //lab6 function3，实现并定义官方要求的全部函数与 stride_sched_class。按三人分工接入 A 的 FIFO/SJF 和 B 的 RR/CFS。保留老师任务标记，将本人负责部分的 YOUR CODE 改为 2411788。不得拿其他 uCore 整体替换框架，不覆盖 A/B 文件。

[RELY]

1. proc.h、sched.h、default_sched.h、skew_heap.h 的真实声明是接口依据。B 已初始化 rq、run_link、time_slice、lab6_run_pool、lab6_stride、lab6_priority，以及 CFS 字段。
2. 只有当前运行进程和 rq 外任务才可以安全修改排序键；运行队列操作由本地中断临界区保护，内核为单 hart。
3. schedule 的 pick_next 调用后立即 dequeue 被选中者。idle 不进入普通队列，睡眠或僵尸不重新排队。
4. 优先级可为 0 或 uint32 最大值；pass 可以跨越 0，但模序的活跃比较范围须在半圈以内。

[GUARANTEE]
void schedule(void);
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class stride_sched_class;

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
```

### 定量性能测试

```text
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
```

### 集成测试和验证

```text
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
```
