# Lab7 同步互斥

本分支为 Lab7 实验提交分支：

- `code/`：实验代码。以官方 Lab7 源码为基础，填入本组 Lab2～Lab6 的实现，并完成本实验各练习与 Challenge。
- `report/`：实验报告 `report.md`、提示词汇总 `prompt.md` 和测试截图 `images/`。

## 编译与运行

```bash
cd code
make qemu        # 启动内核
make grade       # 官方评分（条件变量、哲学家就餐）
```

## Challenge 1：死锁与临界区重入探测

实现位于 `code/kern/sync/deadlock.[ch]`、`code/kern/sync/critical_guard.[ch]`，
测试入口、场景说明与运行日志见 `code/tests/deadlock/README.md` 和 `code/tests/deadlock/results/`。

```bash
cd code
tests/deadlock/run_all.sh
```
