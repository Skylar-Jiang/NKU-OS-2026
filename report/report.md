# Lab7 成员 C：简化 RCU

2411788 马传志，2026-11-30。本文为 C 的 Challenge 2 部分，供三人报告整合。

## 设计

目标是把“移除旧版本引用”和“回收旧对象”分开。读者使用显式 rcu_reader token 进入读侧临界区，再通过 acquire 读取共享指针；写者在 writer_lock 下复制、修改并以 release 发布新对象，把旧对象放入延迟回收队列。发布不会等待旧读者。

rcu_domain 有两代读者计数和一个活动 token 链表。最外层读侧进入登记当前代，嵌套只增加 token 深度，最外层退出才减少该代计数。宽限期由 gp_lock 串行化：翻转当前代后只等待旧代清空，之后的新读者不会延长这一宽限期。判断计数、登记等待与最后读者通知均在本地中断临界区内，避免丢失唤醒。

这不是普通读写锁：读者不获取 writer_lock，不阻塞版本发布；旧、新读者可以同时保留不同的不可变版本。writer_lock 只串行化多个写者之间的读改写。callback_lock 保证并发 barrier 不会越过前一次仍在执行的回收回调。

## 接口与使用限制

- rcu_domain_init、rcu_reader_init、rcu_head_init：使用前初始化，禁止对活动对象重新初始化。
- rcu_read_lock/unlock(domain, token)：支持同 token 嵌套，token 属于当前任务和同一 domain，不跨线程移交，指针不得在最外层退出后继续使用。
- rcu_assign_pointer / rcu_dereference：release 发布与 acquire 订阅；发布后的对象不可原地修改。
- rcu_writer_lock/unlock：写者复制、修改、交换指针的串行化。
- rcu_retire：排队旧对象回调，重复排队和空回调返回 -E_INVAL。
- rcu_synchronize：等待调用前已进入的读侧临界区退出；同一任务在自身读区调用返回 -E_INVAL，避免自等死锁。
- rcu_barrier：回收已排队对象；回调在中断临界区和 GP 锁之外执行，可以释放包含 rcu_head 的对象。回调不允许递归 barrier，同 owner 会被拒绝；回调可再排入新的回收任务，留给下一轮。

适用范围是单 hart 的内核任务上下文。读侧可以跨线程调度或在任务上下文阻塞，因此更接近可睡眠 RCU 的教学模型；没有实现 Linux 默认 RCU 的完整语义。不能从中断处理程序调用会睡眠的 GP、barrier 或 writer_lock。不能把本地关中断当作 SMP 同步；多 hart 需要原子计数、跨核顺序、任务生命周期及更完整的宽限期管理。

## 真实验证

宿主机直接编译生产 rcu.c，通过 16 项检查，启用 ASan/UBSan。平台适配器只提供阻塞信号量、任务身份和模拟单 hart 的短临界区，没有替换 RCU 算法。覆盖嵌套、重复回调、自等拒绝、双 barrier、旧读者保护、新代读者不阻塞本轮回收、双写者和双读者 1000 次更新。所有旧对象恰好回收一次。

QEMU 使用真实 RISC-V 内核线程及官方 Lab7 sem.c/wait.c，观察到：

```text
RCU: published new version while old reader holds old object
RCU: grace period blocked, old object not reclaimed
RCU: old object reclaimed; new-generation reader still active
RCU: 100 updates, 102 objects reclaimed, no inconsistent readers
RCU KERNEL TEST PASS
```

GDB 在 rcu_synchronize、rcu_read_unlock 与释放回调处观察：GP 开始读者计数 {0,1}，旧读者退出后 {1,0}，进入旧对象回收回调时仍是 {1,0}，即新代读者仍受保护而旧版本已经可以回收。原始记录为 code/tests/rcu/results/gdb.txt 和 qemu.txt。

**验证边界：公共 Lab7 目前仍是未迁移的官方起始代码。** QEMU 脚本仅在临时目录导出本组已完成的 origin/lab6 作为线程内核基底，加入真实 Lab7 信号量/等待队列及本 RCU 模块。它不覆盖正式 Lab7 源文件，也不代表条件变量、哲学家或 B 的死锁探测已经完成，更不等于 Lab7 官方基础 100/100。完成公共迁移后，在 init_main 的任务上下文调用 rcu_test_run 再做联合回归。

## 复现与对接

```sh
cd code
bash tests/rcu/run_host.sh
bash tests/rcu/run_qemu.sh
RCU_GDB=1 bash tests/rcu/run_qemu.sh
```

常规内核不会自动调用测试入口；公共启动入口由最终集成阶段统一接入。C 不改 A 的 monitor.c/check_sync.c，不改 B 的死锁探测和底层插桩。原生终端截图仍需现场手动截取，当前文件均为真实日志，没有生成模拟截图。

## 同步基础设施理解

semaphore_t 保存可用资源数量和等待队列。down 在资源不足时通过 wait_current_set 把当前线程设为睡眠并加入队列，然后 schedule 让出 CPU。up 增加资源或把资源交给等待者，wakeup_wait 把等待者变为可运行并移出等待队列。唤醒不是立即执行，线程仍需要调度器选中、上下文恢复后才从 down 继续。RCU 宽限期等待复用这条路径，最后一个旧代读者通过 up 通知回收者。

## 参考

- [Linux 内核：What is RCU](https://docs.kernel.org/RCU/whatisRCU.html)
- [Linux RCU 宽限期与发布要求](https://docs.kernel.org/RCU/Design/Requirements/Requirements.html)

参考的是发布、宽限期及回收的语义；本组实现未直接搬用 Linux 内核源码。
