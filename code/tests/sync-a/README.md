# Lab7 A 专项验证

在 WSL/Linux、现有 RISC-V 工具链和课程 QEMU 环境下，从 `code/` 执行：

```sh
bash tests/sync-a/run_host.sh
make grade
python3 tests/sync-a/run_kernel.py
python3 tests/sync-a/run_kernel.py --gdb
```

宿主机测试提取实际生产函数体并记录 SHA256；POSIX 信号量仅替代内核平台阻塞接口，不重写管程和哲学家算法。启用 UBSan，覆盖无等待者通知、三等待者逐次唤醒、Hoare 让权及再次等待、双条件变量 2000 次交替、27 种局部状态组合、五线程 20000 次进餐及原信号量实现 5000 次进餐。宿主机适配器不验证内核中断与调度。

内核脚本只在临时副本运行官方注入器，正式源码和官方评分文件保持原样。真实 QEMU 验证补足内核线程、信号量、等待队列、定时器和调度路径；GDB 观察等待者/通知者 `PROC_SLEEPING`、`WT_KSEM=256`，以及恢复等待者持有管程时 `next_count=1`、`mutex.value=0`。临时目录由 Python 自动清理。

`results/` 保存本次真实运行日志，不是截图。原生终端截图尚待现场补齐。C 的 RCU 临时联合测试证据和 PR 核查结论见实验报告；这些测试不代表 B 的 Challenge 已完成。
