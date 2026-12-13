# Challenge 1：死锁与临界区重入探测——测试说明

## 实现位置

| 文件 | 内容 |
|---|---|
| `kern/sync/deadlock.[ch]` | 受监控互斥锁 `dl_mutex_t`、资源登记、等待关系、等待图环检测、诊断报告、进入 monitor |
| `kern/sync/critical_guard.[ch]` | 临界区占用探测：非法重入、多线程同时进入、非法退出 |
| `kern/sync/deadlock_test.[ch]` | 基于真实内核线程的测试（默认启动路径不调用） |
| `kern/debug/kmonitor.c` | 新增 monitor 命令 `lockinfo` |

## 运行方式

在 `code/` 目录下执行（需要 `qemu-system-riscv64` 与 `riscv64-unknown-elf-*` 工具链）：

```bash
tests/deadlock/run_all.sh                       # 全部测试 + 全部致命场景，自动检查日志
tests/deadlock/run_qemu.sh all                  # T01–T17 测试套件（测试模式，一次启动）
tests/deadlock/run_qemu.sh deadlock2 "help;kerninfo;lockinfo"   # 单个致命场景，并在 K> 输入命令
GDB=1 tests/deadlock/run_qemu.sh deadlock2      # 在 GDB 下观察锁的完整生命周期
```

`run_qemu.sh` 会把源码复制到临时目录，只在副本的 `init_main` 中插入 `deadlock_test_run("<场景>")`，
不修改工作区，也不影响 `make qemu` / `make grade`。日志保存在 `results/<场景>.txt`。

## 场景

| 场景 | 内容 | 预期 |
|---|---|---|
| `all` | T01–T17（见下表），检测到的错误只记录不停机 | `ALL PASS`，随后 `init check memory pass.` |
| `deadlock2` | 两线程各持一锁再申请对方的锁 | `DEADLOCK`，等待环 2 个线程，进入 monitor |
| `deadlock3` | 三线程环形等待 | `DEADLOCK`，等待环 3 个线程，进入 monitor |
| `selflock` | 持有者再次申请自己的非递归锁 | `SELF-DEADLOCK`，进入 monitor |
| `reentry` | 同一线程重复进入同一临界区 | `REENTRY`，进入 monitor |
| `conflict` | 初值为 2 的信号量当作互斥锁，两个线程同时进入临界区 | `CRITICAL-CONFLICT`，进入 monitor |
| `badunlock` | 释放未被持有的锁 | `BAD-UNLOCK`，进入 monitor |
| `contend` | 两线程正常竞争（供 GDB 观察阻塞、交接、唤醒） | 正常结束 |

| 编号 | 内容 | 编号 | 内容 |
|---|---|---|---|
| T01 | 资源注册与初始状态、重复注册 | T10 | 同线程临界区重入 |
| T02 | 单线程获取与释放 | T11 | 跨线程临界区冲突（T11b：正常锁竞争不误报） |
| T03 | 双线程竞争、阻塞与唤醒 | T12 | 不同临界区 / 不同锁合法嵌套 |
| T04 | trylock 成功与失败，无残留等待边 | T13 | 非法释放、非法退出，状态不被破坏 |
| T05 | 计数信号量生产者/消费者不被误判 | T14 | 销毁、地址复用、无历史残留 |
| T06 | 长等待链无环不误报 | T15 | 5 线程 × 12 轮正常同步压力 |
| T07 | 双线程循环等待 | T16 | monitor 交互（各致命场景的日志） |
| T08 | 三线程循环等待 | T17 | 登记表满、等待表满（65 个线程）、非法参数 |
| T09 | 重复获取非递归锁 | | |

## 适用范围

- 只有 `dl_mutex_t`（单一拥有者、不可递归、不可被剥夺的互斥锁）参与死锁检测；普通计数信号量、
  条件变量与管程内部的信号量、RCU 不纳入，因此不会被误判，但由它们造成的等待也不在检测范围内。
- 元数据用关中断保护，适用于本实验的单核 QEMU（未使用 `-smp`），不是 SMP 安全的实现。
- 持锁线程退出后不会被自动回收锁；检测时会把这种情况标注为“锁被遗弃”，不报告为循环等待。
- monitor 中的 `backtrace` 依赖未实现的 `print_stackframe()`，会触发 panic，请使用 `help`、`kerninfo`、`lockinfo`。
