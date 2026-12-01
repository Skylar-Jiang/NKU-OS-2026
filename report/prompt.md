# Lab7 提示词记录

## 成员 A 2412096-王麒萱

### 阶段 1：实现条件变量等待与通知

[PROMPT]

**任务**：修改 `kern/sync/monitor.c`，实现管程中的条件变量等待和通知功能。

**操作要求**：必须在项目中修改实际文件，按照 `monitor.h` 中的 Hoare 管程伪代码，在 `lab7 function1` 标记位置补全代码，保留原有代码及实验标记。

**输出要求**：按照以下接口和行为规格完成实现，代码简洁，注释与原有代码风格一致，不修改其他文件。

[RELY]

`monitor.h` 中的相关数据结构：

```cpp
typedef struct monitor monitor_t;

typedef struct condvar{
    semaphore_t sem;
    int count;
    monitor_t * owner;
} condvar_t;

typedef struct monitor{
    semaphore_t mutex;
    semaphore_t next;
    int next_count;
    condvar_t *cv;
} monitor_t;
```

`sem.h` 中的可用函数：

```cpp
void up(semaphore_t *sem);
void down(semaphore_t *sem);
```

`monitor_init()` 已完成管程及条件变量初始化。`mutex` 初值为1，`next` 和条件变量信号量初值为0，等待计数初值为0。

[GUARANTEE]

必须实现以下函数：

```cpp
void cond_wait(condvar_t *cvp);
void cond_signal(condvar_t *cvp);
```

保持原有函数签名和数据结构，不新增公开接口。

[SPECIFICATION]

#### cond_wait

**Pre-Condition**:

- 条件变量已初始化，当前进程拥有所属管程的执行权。

**Post-Condition**:

- 当前进程释放管程执行权并阻塞等待，被唤醒后重新获得管程执行权，等待计数正确恢复。

**Case 1**:

- 管程中存在等待恢复执行的通知者，优先将执行权交还给通知者，再等待条件变量通知。

**Case 2**:

- 管程中不存在等待恢复执行的通知者，释放管程互斥信号量，再等待条件变量通知。

**Requirements**:

- 释放管程执行权前增加条件变量等待计数，被唤醒后减少等待计数。
- 不使用忙等待，被唤醒后无需重新申请管程互斥信号量。

#### cond_signal

**Pre-Condition**:

- 条件变量已初始化，当前进程拥有所属管程的执行权。

**Post-Condition**:

- 完成条件变量通知，当前进程返回时拥有管程执行权，等待计数保持正确。

**Case 1**:

- 条件变量没有等待者，直接返回，不保留本次通知。

**Case 2**:

- 条件变量存在等待者，增加管程通知者等待计数，唤醒一个等待进程并交出执行权。当前进程阻塞，恢复执行后减少通知者等待计数。

**Requirements**:

- 遵循 Hoare 管程语义，优先让被唤醒的进程执行。
- 保证同一时刻只有一个进程拥有管程执行权。

### 阶段 2：实现管程版哲学家就餐

[PROMPT]

**任务**：修改 `kern/sync/check_sync.c`，实现基于管程和条件变量的哲学家就餐问题。

**操作要求**：必须在项目中修改实际文件，在 `lab7 function2` 标记位置补全代码，保留原有实验标记、信号量版哲学家就餐代码及线程执行流程。

**输出要求**：按照以下接口和行为规格完成实现，复用现有数据结构和同步接口，不添加无关功能，不修改其他文件。

[RELY]

使用 `check_sync.c` 中已有的宏定义、状态数组及管程变量：

- `N`：哲学家数量。
- `LEFT`、`RIGHT`：当前哲学家的左右邻居编号。
- `THINKING`、`HUNGRY`、`EATING`：哲学家的三种状态。
- 管程版哲学家状态数组。
- 已初始化的哲学家就餐管程及其条件变量数组。

上述变量名和宏定义以当前文件中的实际代码为准，直接复用，不重复定义。

可用同步函数：

```cpp
void down(semaphore_t *sem);
void up(semaphore_t *sem);
void cond_wait(condvar_t *cvp);
void cond_signal(condvar_t *cvp);
```

管程中的 `mutex` 用于互斥访问，`next` 和 `next_count` 用于 Hoare 管程执行权交接，每名哲学家对应一个条件变量。

[GUARANTEE]

必须实现以下函数：

```cpp
static void phi_test_condvar(int32_t i);
static void phi_take_forks_condvar(int32_t i);
static void phi_put_forks_condvar(int32_t i);
```

保持原有函数签名，不新增辅助函数或全局变量。

[SPECIFICATION]

#### phi_test_condvar

**Pre-Condition**:

- 哲学家编号有效，当前进程拥有管程执行权。

**Post-Condition**:

- 根据当前哲学家及左右邻居的状态判断是否允许进餐。

**Case 1**:

- 当前哲学家处于 HUNGRY 状态，且左右邻居均未进餐，将其状态设置为 EATING，并通知对应条件变量。

**Case 2**:

- 不满足进餐条件，保持原有状态，不发送通知。

**Requirements**:

- 必须先更新进餐状态，再发送条件变量通知。
- 保证相邻哲学家不能同时进餐。

#### phi_take_forks_condvar

**Pre-Condition**:

- 哲学家编号有效，当前哲学家处于 THINKING 状态。

**Post-Condition**:

- 当前哲学家获得进餐资格，状态为 EATING，并释放管程执行权。

**Case 1**:

- 进入管程，将自身状态设置为 HUNGRY，检查后满足进餐条件，直接获得进餐资格。

**Case 2**:

- 检查后不满足进餐条件，通过自身条件变量阻塞等待，被唤醒后获得进餐资格。

**Requirements**:

- 状态修改和进餐条件判断必须受到管程保护。
- 离开管程时，若存在等待恢复执行的通知者，优先交还执行权，否则释放管程互斥信号量。

#### phi_put_forks_condvar

**Pre-Condition**:

- 哲学家编号有效，当前哲学家处于 EATING 状态。

**Post-Condition**:

- 当前哲学家恢复 THINKING 状态，左右邻居的进餐条件得到重新检查，管程执行权正确释放。

**Requirements**:

- 进入管程后修改自身状态，分别检查左右邻居是否满足进餐条件。
- 离开管程时遵循 Hoare 管程执行权交接规则。
- 保证状态修改与邻居检查的互斥性，避免死锁和非法资源占用。
