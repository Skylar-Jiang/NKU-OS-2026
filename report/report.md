# Lab7 同步互斥实验：成员 A 与集成核查记录

成员 A：2412096 王麒萱。核查日期：2026-12-01。

## 当前结论

- A 的五个生产函数已经完成，上传的两个源码文件已逐字节同步。公共前序迁移、官方基础测试、补充并发测试和真实 GDB 观察已完成。
- 这不等于三人整个 Lab7 已交付：B 的 Challenge 1 本次未集成；C 的 RCU 仍在草稿 PR。现场截图、三人报告合并和最终 PR 验收仍待完成。
- 本文是 A 部分及核查记录，不冒充 B/C 撰写的完整小组报告。两轮实际提示词存放在同目录的 `prompt.md`。

## 公共基线迁移

`lab7` 分支在操作前已经存在，起点为官方源码提交 `6a9a2b7`。前序实现取自本组已完成的 Lab6 `503d9d6`，其中包含本组 Lab2～Lab5 必要实现；不是把多个独立内核目录拼接起来，也没有用旧版 uCore 替换官方框架。

| 文件 | 迁移内容与适配 |
| --- | --- |
| `kern/mm/default_pmm.c` | First Fit 初始化、分配、释放、合并及管理器；保留 Lab7 官方检查函数 |
| `kern/mm/pmm.c` | 物理内存初始化、映射增删与地址空间复制 |
| `kern/mm/vmm.c` | `dup_mmap`；保留 Lab7 的信号量版 mm 锁 |
| `kern/process/proc.c` | PCB、线程、fork/exec/exit/wait、上下文与启动流程；不迁入缺少对应字段的 CFS 初始化 |
| `kern/process/switch.S`、`kern/trap/trapentry.S` | 被调用者保存寄存器、陷阱入口、恢复与用户/内核栈转换 |
| `kern/trap/trap.c` | 中断、异常和系统调用；定时中断调用 Lab7 的 `run_timer_list`，保留睡眠/唤醒机制 |
| `kern/schedule/*.c`、`sched.h` | RR、Stride、调度主体及 Stride 所需队列状态；保留 Lab7 官方定时器管理，默认 RR |
| `kern/syscall/syscall.c`、`kern/debug/pgdir.c` | 系统调用分发与页表诊断依赖；保留 Lab7 `sys_sleep` |

这次迁移覆盖 Lab7 官方要求的前序填空与运行依赖，不额外接入 Lab6 FIFO/SJF/CFS Challenge 或 Lab5 COW 扩展；普通 fork 沿用本组 Lab6 私有页复制路径。官方实验标记、评分脚本、注入器和测试源码均保留，未调整评分标准。

启动入口位于 `init_main` 的任务上下文，先运行 `check_sync()`，再运行已有用户进程回归。所有检查完成后调用 `sbi_shutdown()`，避免 init 线程返回后触发禁止退出的断言。

## A1：条件变量

`cond_wait` 先增加条件变量的等待计数，随后优先释放 `next` 唤醒已让权的通知者；没有通知者时才释放 `mutex`。当前线程在条件变量信号量上阻塞，恢复时已经获得管程执行权，只减少等待计数，不再次争抢 `mutex`。

`cond_signal` 在没有等待者时直接返回，通知不会存储。有等待者时先增加 `next_count`，通知一名等待者，再在 `next` 上阻塞。被唤醒者退出管程或再次等待时优先归还执行权；通知者恢复后减少 `next_count`。这种让权是 Hoare 语义，不是通知者继续持锁的 Mesa 语义。

## A2：哲学家就餐

`phi_test_condvar` 只在当前哲学家 HUNGRY、左右邻居均非 EATING 时，先写入 EATING 再通知。`phi_take_forks_condvar` 在管程内登记 HUNGRY 并检查条件，不满足就等待；`phi_put_forks_condvar` 在管程内恢复 THINKING，再检查左右邻居。两个入口退出时都优先唤醒 `next`，否则释放 `mutex`。

Hoare 交接保证等待者恢复时条件仍成立，因此这里的单次 `if` 与提供的管程模型一致。相邻哲学家不会同时得到进餐资格；已运行的有限并发测试均完成，但测试结果不构成任意调度下严格无饥饿的数学证明。

## A3：真实验证

### 官方基础评分

从正式 `code/` 执行原样的 `make grade`，实际结果：

```text
  - condition variable: PASS (50/50)
  - philosopher monitor: PASS (50/50)
Total Score: 100/100
```

命令退出码为 0。记录见 `code/tests/sync-a/results/grade.txt`。官方检查本身覆盖空通知、多等待者逐次唤醒、Hoare 交接、二次等待、进餐条件、左右邻居阻塞和并发观察。

### 独立补充测试

`bash tests/sync-a/run_host.sh` 提取生产函数体，使用 POSIX 阻塞信号量作为平台适配器并启用 UBSan。实际结果为 `SUMMARY checks=7 failed=0`，退出码 0：

1. 无等待者通知不留下信号量令牌。
2. 三线程等待，每次 signal 只唤醒一名等待者。
3. 等待者再次等待时将管程归还通知者。
4. 两个条件变量交替完成 2000 次操作。
5. 当前哲学家与两个邻居的 27 种状态组合。
6. 五线程共完成 20000 次管程版进餐，逐次在保护下检查邻居互斥。
7. 原信号量版本完成 5000 次进餐，回归检查通过。

宿主机适配器不验证内核中断或上下文切换。`python3 tests/sync-a/run_kernel.py --gdb` 在临时副本使用原样的官方注入器，补充真实 RISC-V 线程、信号量、定时器、睡眠、唤醒和调度验证。QEMU 完成官方两项检查、两版各五名哲学家退出、用户进程回归与内存检查，最后正常关机。

### GDB 观察

真实断点记录显示：

- 等待者在 `cond_wait -> down -> __down -> schedule` 路径上成为 `PROC_SLEEPING`，`wait_state=256`，即 `WT_KSEM`。
- 通知者在 `cond_signal -> down(next) -> schedule` 路径上同样阻塞，而不是继续独占管程。
- 等待者从 `down(cv.sem)` 返回时，`next_count=1`，`mutex.value=0`，说明通知者正在等待，外部线程不能借 mutex 进入。

脚本与真实日志见 `code/tests/sync-a/observe.gdb`、`results/gdb.txt`、`results/gdb-qemu.txt`。这些文件是日志，不是现场终端截图；截图尚待现场补充。

## 本次实际问题与修复

1. 原始 Lab7 尚缺前序代码，`make -j4` 在 `free_list`、`nr_free` 等未定义处失败，退出码 2。
2. 初次迁移遗漏 `.S` 文件，链接暴露 `switch_to` 缺失；补入本组上下文切换及陷阱恢复代码，而非使用空桩。
3. 系统调用分发依赖 `error.h` 和 `print_pgdir`；补齐头文件及本组页表诊断实现后完成链接。
4. 初次实际 QEMU 虽完成同步与内存检查，但 `init_main` 返回触发 `initproc exit`。改为有限验收完成后关机，最终内核复跑检查不再出现该 panic。
5. 新增宿主机测试初版提取器没有兼容函数签名后的原有注释，且 `-Werror` 触发官方初始化函数的有符号比较告警。调整测试提取器和告警设置，生产源码未为迎合测试而改写。

## 同步基础设施理解题

`semaphore_t` 保存可用计数和等待队列；`wait_queue_t` 维护等待节点及线程关系。`down` 在关中断保护下先检查资源，无资源时由 `wait_current_set` 将当前线程设为睡眠并登记队列，然后调用 `schedule` 让出 CPU。`up` 有等待者时直接交付资源并调用 `wakeup_wait`，没有等待者时才增加可用计数。`try_down` 不进入阻塞路径，资源不足时返回失败。

`wait_queue_init` 初始化队列；`wait_current_set` 关联线程、等待标志和节点；`wakeup_wait` 根据参数移除节点并通过 `wakeup_proc` 把线程改成可运行、加入就绪队列；`wakeup_first` 处理队首等待者。准确签名以本版本头文件为准，不能将手册的简写误认为可直接复制的完整调用。

线程被唤醒不等于已经获得 CPU。调度器必须选中线程，`proc_run/switch_to` 恢复其现场后，它才能从原 `schedule` 返回并继续执行 `down` 后续清理。关中断临界区将检查、登记等待与通知方互斥，避免资源释放发生在“检查失败但尚未入队”的间隙。

## C：Lab7 RCU 核查

核查对象：[PR #5](https://github.com/Skylar-Jiang/NKU-OS-2026/pull/5)，提交 `a904e6549f7b7a2d2457e1c453b20ebfb518eb10`。查询时为 open、draft、未合并。新增模块包含显式读者 token、嵌套管理、release/acquire 指针发布、双代际宽限期、写者串行化及延迟回调，没有用普通读写锁替代 RCU。

本次直接复跑其生产 `rcu.c` 宿主机测试，得到 `SUMMARY checks=16 failed=0`，退出码 0，ASan/UBSan 通过，包括双写者 1000 次更新和恰好一次回收。

另在正式 Lab7 前序基线的**私有副本**加入 C 的五个源码文件，仅在 `init_main` 的任务上下文插入 `rcu_test_run()`；同一内核运行 RCU 测试、A 官方测试及原有回归。实际出现：

```text
RCU: published new version while old reader holds old object
RCU: grace period blocked, old object not reclaimed
RCU: old object reclaimed; new-generation reader still active
RCU: 100 updates, 102 objects reclaimed, no inconsistent readers
RCU KERNEL TEST PASS
```

A 官方两项 PASS 和 `init check memory pass.` 同时出现。GDB 进一步观察旧代读者退出前 `{0,1}`，退出后及旧对象回收时 `{1,0}`；新代读者尚在，旧批次已经可以回收。外部核查目录 `D:/Documents/ChatGPT/OS/lab7-integration-20261201/` 保存原始联合运行和 GDB 日志；仓库 `code/tests/sync-a/results/c7-*.txt` 也保留本次结果。

**结论：C 的 Lab7 独立模块实现和已声明测试得到验证，并且这次补做了与 A/公共基线的临时联合验证；正式合并、常设测试入口、B 联调及截图仍待完成。** 单 hart、任务上下文、显式 token 的约束仍然存在，不能据此声称支持 SMP 或完整 Linux RCU。C 原有 `run_qemu.sh` 硬编码其本机路径并依赖旧的临时 Lab6 基底，后续应与正式集成入口一起调整。

## C：Lab8 进程与 Pipe 核查

核查对象：[PR #6](https://github.com/Skylar-Jiang/NKU-OS-2026/pull/6)，提交 `4a8ea8b3257919bbaed0f4f64738321d65a1bcfe`。查询时为 open、draft、未合并。

`alloc_proc` 初始化 `filesp` 与调度字段；`proc_run` 切换页表、刷新 TLB 并恢复中断状态；`do_fork` 依次构造内核栈、文件表、地址空间和首次运行现场，在发布前完成初始化，失败路径逆序回收。`CLONE_FS` 共享与普通文件表复制路径分别处理引用。

本次复跑其真实 `proc.o` 和 Pipe 设计头文件交叉编译，通过；宿主机提取生产函数体检查得到 `SUMMARY checks=20 failed=0 live_allocations=0`，退出码 0。该适配器替代了文件复制、分配、mm、satp 和上下文切换等平台依赖，因此并不证明真实磁盘、VFS、用户态文件描述符继承或进程退出路径已完成整体验收。

Pipe 的 C 结构体、接口和报告讨论了环形缓冲、EOF/断管、阻塞唤醒、小写入原子性、端点引用和回收。官方 Lab8 Challenge 1 要求概要设计和接口/结构体，并不要求完整驱动；因此“没有可运行 Pipe 驱动”本身不是这一设计题的缺项。

**结论：C 的 Lab8 所声明独立实现、编译、20 项控制流检查及 Pipe 设计已交付；完整 QEMU、Shell、官方评分、真实 FD 继承/退出回收及联合验收仍待完成。** 本次只审查 Lab8，不修改其正式分支，也不把 Lab8 `proc.c` 整体覆盖到 Lab7。

## 后续清单

- A：补原生终端截图与现场原理验收；保留现有提示词、源码、独立测试、GDB 和提交记录。
- B：按既定分工提交死锁/重入探测、monitor 接入及真实异常测试。
- C：将已验证模块通过 PR 正式接入公共分支；处理 RCU 常设测试入口与可移植测试脚本；Lab8 补完整内核和 FD 验收。
- 共同：合并报告、核对截图与 Prompt，三个模块集成后重新跑官方基础和两个 Challenge。当前分支只包含公共迁移和 A，不包含对 C 草稿 PR 的正式合并。
