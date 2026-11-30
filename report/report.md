# Lab8 成员 C：进程管理与 UNIX Pipe 设计

马传志，2411788。当前基线为官方 Lab8 源码；公共的 Lab2～Lab7 迁移尚未完成。本分支仅完成成员 C 的函数及专用辅助函数，未改动成员 A 的 `load_icode()` 和成员 B 的 SFS 读写实现。

## 实现与理解

`alloc_proc()` 先清零 PCB，然后设置尚未分配的 pid、初始进程状态及启动页表，初始化调度链表和堆节点，最后明确令 `filesp=NULL`。刚创建 PCB 不代表已经拥有文件表，文件表要在 fork 资源准备阶段取得。

`proc_run()` 在中断保护下更新 current，使用下一进程的页表设置 satp，刷新 TLB，再通过 switch_to 切换 context。返回时恢复进入临界区之前的中断状态，而不是无条件开中断。切换到当前进程则直接跳过。

`do_fork()` 按 PCB、内核栈、文件表、地址空间、trapframe/context 的顺序准备资源。只有资源准备完成后，才在临界区分配 PID、加入哈希表和父子链、唤醒新进程。`copy_files()` 沿用官方实现：`CLONE_FS` 共享文件表并增加表引用，普通 fork 新建文件表并调用 `dup_files()`。地址空间复制失败时必须先 `put_files()`，再释放栈和 PCB。文件表复制失败则由 copy_files 清理其内部未发布的表，外层只清理此前成功的栈和 PCB。

专用辅助函数 `copy_mm()`、`copy_thread()` 按前序实验逻辑适配官方 Lab8 接口。前者处理内核线程、CLONE_VM 共享与独立复制，并在部分复制失败时释放映射和页表；后者复制 trapframe，使子进程 a0 为 0，把首次 context 返回地址设为 forkret。用户子进程保留用户栈；内核线程首次使用新内核栈上的现场。此处只处理创建阶段，不改动退出或 ELF 加载逻辑。

注意：共享文件表和共享打开文件对象是不同层次。当前官方文件表复制调用原有文件条目复制逻辑，本分支没有声称实现了 Linux 的全部共享偏移语义。后续集成需验证真实 fd 操作，而不仅是 filesp 地址。

## 验证及范围

1. `bash tests/member-c/compile.sh`：实际 `kern/process/proc.c` 强制重新交叉编译通过，Pipe 设计头文件语法检查通过，日志 `tests/member-c/results/compile.txt`。
2. `bash tests/member-c/run_host.sh`：从生产文件提取真实函数体，使用官方 PCB 和文件表结构，配合宿主机分配器、文件表/mm/中断/页表适配器执行控制流测试。20 项通过，ASan/UBSan 未报告问题，最终受跟踪分配为 0。提取函数 SHA256 保存在 extracted-functions.json。
3. 覆盖 PCB 初始化、CLONE_FS 共享、独立文件表、父子登记、子进程返回值、PCB/栈/文件表/地址空间失败回滚、CLONE_VM、用户栈保留、同进程跳过切换及中断状态恢复。

宿主机适配器没有真实执行 RISC-V switch_to，也没有完整模拟 VFS、磁盘或用户 fd 读写。不能以这 20 项代替 QEMU 系统验收。官方 starter 中尚有前序迁移空缺以及 A、B 的未实现功能，故本分支没有宣称 `make grade`、Shell、hello、forktest 已通过。公共迁移合入后，需再做真实用户态 fork、文件描述符继承、文件表共享/独立复制、退出回收及 GDB 检查。

测试夹具首次编译时，提取出的 set_links 定义排在 do_fork 后且缺少前置声明；调整提取顺序后编译通过。这是测试工具的声明顺序问题，不记成内核 bug。未编造其他调试经历。

## Challenge 1

完整概要设计见 [pipe-design.md](pipe-design.md)，包含环形缓冲区、端点引用、阻塞与唤醒、EOF、断管、原子小写入、失败回滚及预定测试。C 结构体和接口声明位于 `kern/fs/pipe_design.h`，尚未注册为运行中的 VFS 驱动。按照本次官方要求提交设计，不把未执行的建议测试列为通过。

## SPEC 与交付

- 输入：官方 Lab8 框架、clone_flags、父进程 trapframe、已有 filesp/mm。
- 输出：合法且可调度的子进程，或失败并回收本次取得的资源；完成 Pipe 的概要设计。
- 限制：只修改 C 负责的三个函数及专用辅助函数，保留官方标记，不覆盖 A/B 实现，不修改评分标准。
- 验收：生产目标文件编译、真实函数体控制流测试；集成后补 QEMU、官方评分和 fd 生命周期验证。

提示词整理见 prompt.md。当前交付为 C 的可合并代码、设计和独立测试，并非全组 Lab8 最终验收结果。
