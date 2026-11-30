# RCU 独立验证

run_host.sh：生产 rcu.c + pthread 平台适配，ASan/UBSan，16 项。
run_qemu.sh：临时导出本组 origin/lab6，加入官方 Lab7 sem/wait 与 RCU，运行真实内核线程测试；不是 Lab7 基础评分。
RCU_GDB=1 开启端口12487观察 GP、旧读者退出及回收。

平台适配不改变算法。默认内核不调用测试入口；不要把测试副本整体复制回 Lab7。公共基线迁移后调用 rcu_test_run 联合验证。
