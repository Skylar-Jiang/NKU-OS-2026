#include <defs.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <error.h>
#include <sem.h>
#include <proc.h>
#include <sched.h>
#include <deadlock.h>
#include <deadlock_test.h>
#include <critical_guard.h>

/*
 * Real-thread tests for the tracked mutexes. Every scenario creates uCore
 * kernel threads, makes them contend through dl_mutex_lock()/unlock() and
 * reaps them with do_wait(), so the scheduler, do_sleep() timers and the
 * semaphore wait queues are all exercised for real.
 */

static int failures;
static int checks;

#define EXPECT(cond, ...)                                              \
    do {                                                               \
        checks++;                                                      \
        if (!(cond)) {                                                 \
            failures++;                                                \
            cprintf("[LAB7-B][TEST] FAIL %s:%d: ", __FILE__, __LINE__); \
            cprintf(__VA_ARGS__);                                      \
            cprintf("\n");                                             \
        }                                                              \
    } while (0)

static int
spawn(int (*fn)(void *), void *arg, const char *name) {
    int pid = kernel_thread(fn, arg, 0);
    assert(pid > 0);
    set_proc_name(find_proc(pid), name);
    return pid;
}

static void
reap(int pid) {
    int ret = do_wait(pid, NULL);
    EXPECT(ret == 0, "do_wait(%d) = %d", pid, ret);
}

/* wait (by sleeping, not by guessing) until proc is blocked on lock */
static void
wait_until_blocked(int pid, dl_mutex_t *lock) {
    int i;
    for (i = 0; i < 1000; i++) {
        struct proc_struct *p = find_proc(pid);
        if (p != NULL && dl_waiting_on(p) == lock && p->state == PROC_SLEEPING) {
            return;
        }
        do_sleep(1);
    }
    panic("pid %d never blocked on lock #%u\n", pid, lock->serial);
}

static void
begin(const char *id, const char *title) {
    cprintf("[LAB7-B][TEST] %s %s\n", id, title);
}

static void
end(const char *id, int failures_before) {
    EXPECT(dl_check_consistency() == 0, "%s: records inconsistent", id);
    cprintf("[LAB7-B][TEST] %s %s\n", id, failures == failures_before ? "PASS" : "FAIL");
}

/* ---------------- T01 registration ---------------- */

static dl_mutex_t r1, r2, r3;

static void
t01_register(void) {
    int f = failures, n = dl_registered_count();
    begin("T01", "resource registration and initial state");
    EXPECT(dl_mutex_init(&r1, "R1") == 0, "init R1");
    EXPECT(dl_mutex_init(&r2, "R2") == 0, "init R2");
    EXPECT(r1.serial != r2.serial, "ids must differ");
    EXPECT(dl_mutex_owner(&r1) == NULL && r1.sem.value == 1, "R1 starts free");
    EXPECT(dl_waiting_on(current) == NULL, "no wait record");
    EXPECT(dl_registered_count() == n + 2, "registered count");
    EXPECT(dl_mutex_init(&r1, "R1-again") == -E_EXISTS, "double registration refused");
    EXPECT(strcmp(r1.name, "R1") == 0, "identity unchanged after refused init");
    end("T01", f);
}

/* ---------------- T02 single thread ---------------- */

static void
t02_single(void) {
    int f = failures, i;
    begin("T02", "single thread lock/unlock");
    for (i = 0; i < 3; i++) {
        EXPECT(dl_mutex_lock(&r1) == 0, "lock");
        EXPECT(dl_mutex_owner(&r1) == current, "owner is current");
        EXPECT(dl_held_count(current) == 1, "holds one");
        EXPECT(dl_mutex_unlock(&r1) == 0, "unlock");
        EXPECT(dl_mutex_owner(&r1) == NULL && r1.sem.value == 1, "free again");
    }
    end("T02", f);
}

/* ---------------- T03 two threads contend ---------------- */

static int t03_counter;
static int t03_inside;

static int
t03_worker(void *arg) {
    int i;
    for (i = 0; i < 4; i++) {
        dl_mutex_lock(&r1);
        EXPECT(dl_mutex_owner(&r1) == current, "owner after wakeup");
        t03_inside++;
        EXPECT(t03_inside == 1, "mutual exclusion");
        int v = t03_counter;
        do_sleep(2);                 /* force the other thread to block */
        t03_counter = v + 1;
        t03_inside--;
        dl_mutex_unlock(&r1);
        do_sleep(1);
    }
    return 0;
}

static void
t03_contend(void) {
    int f = failures;
    begin("T03", "two threads contend, block and wake up");
    t03_counter = t03_inside = 0;
    int a = spawn(t03_worker, NULL, "t03_a");
    int b = spawn(t03_worker, NULL, "t03_b");
    reap(a);
    reap(b);
    EXPECT(t03_counter == 8, "counter %d", t03_counter);
    EXPECT(dl_mutex_owner(&r1) == NULL && dl_waiter_count() == 0, "clean after run");
    end("T03", f);
}

/* ---------------- T04 trylock ---------------- */

static semaphore_t t04_held, t04_done;

static int
t04_holder(void *arg) {
    dl_mutex_lock(&r2);
    up(&t04_held);
    down(&t04_done);
    dl_mutex_unlock(&r2);
    return 0;
}

static void
t04_trylock(void) {
    int f = failures;
    begin("T04", "non-blocking acquire success and failure");
    EXPECT(dl_mutex_trylock(&r2), "trylock on free lock");
    EXPECT(dl_mutex_owner(&r2) == current, "owner after trylock");
    dl_mutex_unlock(&r2);

    sem_init(&t04_held, 0);
    sem_init(&t04_done, 0);
    int pid = spawn(t04_holder, NULL, "t04_holder");
    down(&t04_held);
    EXPECT(!dl_mutex_trylock(&r2), "trylock on held lock fails");
    EXPECT(dl_waiting_on(current) == NULL, "failed trylock leaves no wait edge");
    EXPECT(dl_waiter_count() == 0, "no waiters");
    EXPECT(dl_mutex_owner(&r2) == find_proc(pid), "owner unchanged");
    up(&t04_done);
    reap(pid);
    end("T04", f);
}

/* ---------------- T05 counting semaphore ---------------- */

static semaphore_t t05_slots, t05_items;
static int t05_produced, t05_consumed;

static int
t05_producer(void *arg) {
    int i;
    for (i = 0; i < 6; i++) {
        down(&t05_slots);
        t05_produced++;
        up(&t05_items);
        do_sleep(1);
    }
    return 0;
}

static int
t05_consumer(void *arg) {
    int i;
    for (i = 0; i < 6; i++) {
        down(&t05_items);           /* blocks often: counting semaphore */
        t05_consumed++;
        up(&t05_slots);
        do_sleep(2);
    }
    return 0;
}

static void
t05_counting(void) {
    int f = failures, v = dl_violation_count();
    begin("T05", "counting semaphore producer/consumer is not tracked");
    sem_init(&t05_slots, 2);
    sem_init(&t05_items, 0);
    t05_produced = t05_consumed = 0;
    int c = spawn(t05_consumer, NULL, "t05_cons");
    int p = spawn(t05_producer, NULL, "t05_prod");
    reap(p);
    reap(c);
    EXPECT(t05_produced == 6 && t05_consumed == 6, "all items transferred");
    EXPECT(dl_violation_count() == v, "no false report");
    EXPECT(dl_waiter_count() == 0, "semaphore waits are not tracked mutex waits");
    end("T05", f);
}

/* ---------------- T06 long chain without a cycle ---------------- */

#define CHAIN 4
static dl_mutex_t chain_lock[CHAIN];
static semaphore_t t06_go;

/* thread i holds chain_lock[i] and waits for chain_lock[i+1]; the last
 * owner is not waiting and releases after the whole chain has formed */
static int
t06_link(void *arg) {
    int i = (int)(intptr_t)arg;
    dl_mutex_lock(&chain_lock[i]);
    up(&t06_go);
    if (i + 1 < CHAIN) {
        EXPECT(dl_mutex_lock(&chain_lock[i + 1]) == 0, "chain lock %d", i + 1);
        dl_mutex_unlock(&chain_lock[i + 1]);
    } else {
        do_sleep(20);               /* let 0..CHAIN-2 block behind us */
    }
    dl_mutex_unlock(&chain_lock[i]);
    return 0;
}

static void
t06_chain(void) {
    int f = failures, v = dl_violation_count(), i, pids[CHAIN];
    begin("T06", "long wait chain without a cycle");
    sem_init(&t06_go, 0);
    for (i = 0; i < CHAIN; i++) {
        dl_mutex_init(&chain_lock[i], "CHAIN");
    }
    /* start from the tail so that every lock is held before it is wanted */
    for (i = CHAIN - 1; i >= 0; i--) {
        pids[i] = spawn(t06_link, (void *)(intptr_t)i, "t06_link");
        down(&t06_go);
    }
    for (i = 0; i + 1 < CHAIN; i++) {
        wait_until_blocked(pids[i], &chain_lock[i + 1]);
    }
    EXPECT(dl_waiter_count() == CHAIN - 1, "%d waiters", dl_waiter_count());
    dl_report_t r;
    memset(&r, 0, sizeof(r));
    EXPECT(!deadlock_detect(find_proc(pids[0]), &r), "no cycle from the head");
    EXPECT(r.chain_len == CHAIN - 1, "chain length %d", r.chain_len);
    EXPECT(dl_check_consistency() == 0, "consistent while blocked");
    for (i = 0; i < CHAIN; i++) {
        reap(pids[i]);
    }
    EXPECT(dl_violation_count() == v, "no false report");
    for (i = 0; i < CHAIN; i++) {
        EXPECT(dl_mutex_destroy(&chain_lock[i]) == 0, "destroy chain lock");
    }
    end("T06", f);
}

/* ---------------- T07/T08 circular wait ---------------- */

#define RING_MAX 3
static dl_mutex_t ring_lock[RING_MAX];
static semaphore_t ring_held[RING_MAX];
static int ring_n;
static int ring_pid[RING_MAX];
static int ring_result[RING_MAX];

/*
 * Thread i takes ring_lock[i], waits until every thread holds its first
 * lock (barrier, no timing guess), then asks for ring_lock[(i+1) % n].
 * Threads 0..n-2 block first; the last thread closes the cycle.
 */
static int
ring_thread(void *arg) {
    int i = (int)(intptr_t)arg, k;
    dl_mutex_lock(&ring_lock[i]);
    for (k = 0; k < ring_n; k++) {
        up(&ring_held[k]);
    }
    for (k = 0; k < ring_n; k++) {
        down(&ring_held[i]);
    }
    if (i == ring_n - 1) {
        for (k = 0; k + 1 < ring_n; k++) {
            wait_until_blocked(ring_pid[k], &ring_lock[k + 1]);
        }
    }
    ring_result[i] = dl_mutex_lock(&ring_lock[(i + 1) % ring_n]);
    if (ring_result[i] == 0) {
        dl_mutex_unlock(&ring_lock[(i + 1) % ring_n]);
    }
    dl_mutex_unlock(&ring_lock[i]);
    return 0;
}

static void
ring_start(int n, const char *names[]) {
    int i;
    ring_n = n;
    for (i = 0; i < n; i++) {
        dl_mutex_init(&ring_lock[i], names[i]);
        sem_init(&ring_held[i], 0);
        ring_result[i] = 1;
    }
    for (i = 0; i < n; i++) {
        ring_pid[i] = spawn(ring_thread, (void *)(intptr_t)i, "ring");
    }
}

static void
ring_finish(int n) {
    int i;
    for (i = 0; i < n; i++) {
        reap(ring_pid[i]);
        dl_mutex_destroy(&ring_lock[i]);
    }
}

static void
ring_check(const char *id, int n) {
    int f = failures, v = dl_violation_count(), i;
    static const char *names[] = {"RA", "RB", "RC"};
    ring_start(n, names);
    ring_finish(n);
    const dl_report_t *r = dl_last_report();
    EXPECT(dl_violation_count() == v + 1, "exactly one report");
    EXPECT(r->kind == DL_DEADLOCK, "kind %s", dl_kind_name(r->kind));
    EXPECT(r->chain_len == n, "cycle of %d threads, got %d", n, r->chain_len);
    EXPECT(r->pid == ring_pid[n - 1], "detected by the thread closing the cycle");
    for (i = 0; i < n && i < r->chain_len; i++) {
        /* chain starts at the requester and follows the edges */
        int expect = ring_pid[(n - 1 + i) % n];
        EXPECT(r->chain[i].pid == expect, "node %d pid %d != %d", i, r->chain[i].pid, expect);
        EXPECT(r->chain[i].held >= 1, "hold and wait at node %d", i);
    }
    EXPECT(r->mutual_exclusion && r->hold_and_wait && r->no_preemption && r->circular_wait,
           "four conditions");
    EXPECT(ring_result[n - 1] != 0, "closing request refused");
    for (i = 0; i + 1 < n; i++) {
        EXPECT(ring_result[i] == 0, "thread %d continued after the cycle was broken", i);
    }
    EXPECT(dl_waiter_count() == 0, "no wait edges left");
    end(id, f);
}

static void
t07_two(void) {
    begin("T07", "two-thread circular wait");
    ring_check("T07", 2);
}

static void
t08_three(void) {
    begin("T08", "three-thread circular wait");
    ring_check("T08", 3);
}

/* ---------------- T09 self deadlock ---------------- */

static void
t09_self(void) {
    int f = failures, v = dl_violation_count();
    begin("T09", "thread re-locks its own non-recursive mutex");
    dl_mutex_lock(&r1);
    EXPECT(dl_mutex_lock(&r1) != 0, "second lock refused instead of blocking forever");
    EXPECT(dl_violation_count() == v + 1 && dl_last_report()->kind == DL_SELF_DEADLOCK, "reported");
    EXPECT(dl_mutex_owner(&r1) == current && dl_waiter_count() == 0, "state unchanged");
    dl_mutex_unlock(&r1);
    end("T09", f);
}

/* ---------------- T10 re-entry ---------------- */

static critical_guard_t cs1, cs2;

static void
t10_reentry(void) {
    int f = failures, v = dl_violation_count();
    begin("T10", "same thread re-enters a non-reentrant critical section");
    critical_guard_init(&cs1, "CS1");
    EXPECT(critical_guard_enter(&cs1) == 0, "first entry");
    EXPECT(critical_guard_enter(&cs1) != 0, "second entry reported");
    const dl_report_t *r = dl_last_report();
    EXPECT(dl_violation_count() == v + 1 && r->kind == DL_REENTRY, "kind %s", dl_kind_name(r->kind));
    EXPECT(r->pid == current->pid && r->owner_pid == current->pid, "pids");
    EXPECT(critical_guard_owner(&cs1) == current, "owner kept");
    EXPECT(critical_guard_exit(&cs1) == 0, "exit");
    EXPECT(critical_guard_owner(&cs1) == NULL, "empty");
    end("T10", f);
}

/* ---------------- T11 conflict ---------------- */

/* A deliberately broken "mutex": the semaphore starts at 2, so two
 * threads pass it. The guard behind it must notice both inside. */
static semaphore_t t11_broken, t11_inside;
static critical_guard_t t11_cs;
static int t11_ret[2];
static int t11_pid[2];

static int
t11_worker(void *arg) {
    int i = (int)(intptr_t)arg;
    down(&t11_broken);
    if (i == 1) {
        down(&t11_inside);          /* worker 0 is inside for sure */
    }
    t11_ret[i] = critical_guard_enter(&t11_cs);
    if (i == 0) {
        up(&t11_inside);
        do_sleep(5);                /* still inside while worker 1 enters */
    }
    if (t11_ret[i] == 0) {
        critical_guard_exit(&t11_cs);
    }
    up(&t11_broken);
    return 0;
}

static void
t11_conflict(void) {
    int f = failures, v = dl_violation_count();
    begin("T11", "two threads inside one critical section");
    critical_guard_init(&t11_cs, "BROKEN-CS");
    sem_init(&t11_broken, 2);
    sem_init(&t11_inside, 0);
    t11_pid[0] = spawn(t11_worker, (void *)0, "t11_first");
    t11_pid[1] = spawn(t11_worker, (void *)1, "t11_second");
    reap(t11_pid[0]);
    reap(t11_pid[1]);
    const dl_report_t *r = dl_last_report();
    EXPECT(t11_ret[0] == 0 && t11_ret[1] != 0, "second entry reported");
    EXPECT(dl_violation_count() == v + 1 && r->kind == DL_CRITICAL_CONFLICT, "kind %s", dl_kind_name(r->kind));
    EXPECT(r->owner_pid == t11_pid[0] && r->pid == t11_pid[1], "owner %d intruder %d", r->owner_pid, r->pid);
    EXPECT(critical_guard_owner(&t11_cs) == NULL, "section empty afterwards");
    end("T11", f);
}

/* the same section behind a correct tracked mutex: contention only */
static dl_mutex_t t11_lock;
static critical_guard_t t11_ok_cs;

static int
t11_correct_worker(void *arg) {
    int i;
    for (i = 0; i < 3; i++) {
        dl_mutex_lock(&t11_lock);
        critical_guard_enter(&t11_ok_cs);
        do_sleep(2);
        critical_guard_exit(&t11_ok_cs);
        dl_mutex_unlock(&t11_lock);
    }
    return 0;
}

static void
t11_contention(void) {
    int f = failures, v = dl_violation_count();
    begin("T11b", "lock contention in front of a section is not a conflict");
    dl_mutex_init(&t11_lock, "CS-LOCK");
    critical_guard_init(&t11_ok_cs, "GOOD-CS");
    int a = spawn(t11_correct_worker, NULL, "t11_ok_a");
    int b = spawn(t11_correct_worker, NULL, "t11_ok_b");
    int c = spawn(t11_correct_worker, NULL, "t11_ok_c");
    reap(a);
    reap(b);
    reap(c);
    EXPECT(dl_violation_count() == v, "no false report");
    EXPECT(t11_ok_cs.entries == 9, "entries %u", t11_ok_cs.entries);
    dl_mutex_destroy(&t11_lock);
    end("T11b", f);
}

/* ---------------- T12 nesting ---------------- */

static void
t12_nesting(void) {
    int f = failures, v = dl_violation_count();
    begin("T12", "different critical sections nest legally");
    critical_guard_init(&cs2, "CS2");
    EXPECT(critical_guard_enter(&cs1) == 0, "enter CS1");
    EXPECT(critical_guard_enter(&cs2) == 0, "enter CS2 inside CS1");
    EXPECT(dl_mutex_lock(&r1) == 0 && dl_mutex_lock(&r2) == 0, "two tracked mutexes");
    EXPECT(dl_held_count(current) == 2, "holds two");
    dl_mutex_unlock(&r2);
    dl_mutex_unlock(&r1);
    EXPECT(critical_guard_exit(&cs2) == 0 && critical_guard_exit(&cs1) == 0, "exits");
    EXPECT(dl_violation_count() == v, "no false report");
    end("T12", f);
}

/* ---------------- T13 bad release / exit ---------------- */

static semaphore_t t13_go, t13_done;

static int
t13_owner(void *arg) {
    dl_mutex_lock(&r1);
    critical_guard_enter(&cs1);
    up(&t13_go);
    down(&t13_done);
    critical_guard_exit(&cs1);
    dl_mutex_unlock(&r1);
    return 0;
}

static void
t13_bad_release(void) {
    int f = failures, v = dl_violation_count();
    begin("T13", "illegal unlock and illegal exit");
    EXPECT(dl_mutex_unlock(&r1) != 0, "unlock of a free mutex");
    EXPECT(dl_last_report()->kind == DL_BAD_UNLOCK, "BAD-UNLOCK");
    EXPECT(r1.sem.value == 1 && dl_mutex_owner(&r1) == NULL, "count not raised");
    EXPECT(critical_guard_exit(&cs1) != 0, "exit of an empty section");
    EXPECT(dl_last_report()->kind == DL_BAD_EXIT, "BAD-EXIT");

    sem_init(&t13_go, 0);
    sem_init(&t13_done, 0);
    int pid = spawn(t13_owner, NULL, "t13_owner");
    down(&t13_go);
    EXPECT(dl_mutex_unlock(&r1) != 0, "unlock by non-owner");
    EXPECT(dl_mutex_owner(&r1) == find_proc(pid), "owner unchanged");
    EXPECT(critical_guard_exit(&cs1) != 0, "exit by non-owner");
    EXPECT(critical_guard_owner(&cs1) == find_proc(pid), "section owner unchanged");
    up(&t13_done);
    reap(pid);
    EXPECT(dl_violation_count() == v + 4, "four reports");
    EXPECT(dl_mutex_owner(&r1) == NULL && critical_guard_owner(&cs1) == NULL, "clean");
    end("T13", f);
}

/* ---------------- T14 reuse and cleanup ---------------- */

static void
t14_reuse(void) {
    int f = failures;
    begin("T14", "destroy, address reuse and state cleanup");
    dl_mutex_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    EXPECT(dl_mutex_init(&tmp, "TMP") == 0, "init");
    uint32_t old = tmp.serial;
    dl_mutex_lock(&tmp);
    EXPECT(dl_mutex_destroy(&tmp) == -E_BUSY, "destroy of held lock refused");
    dl_mutex_unlock(&tmp);
    EXPECT(dl_mutex_destroy(&tmp) == 0, "destroy");
    EXPECT(!dl_mutex_valid(&tmp), "not valid after destroy");
    EXPECT(dl_mutex_lock(&tmp) == -E_INVAL, "lock after destroy refused");
    EXPECT(dl_mutex_init(&tmp, "TMP2") == 0, "re-init at same address");
    EXPECT(tmp.serial != old, "new identity");
    EXPECT(dl_mutex_owner(&tmp) == NULL, "no inherited owner");
    EXPECT(dl_mutex_destroy(&tmp) == 0, "destroy again");
    end("T14", f);
}

/* ---------------- T15 stress ---------------- */

#define T15_THREADS 5
#define T15_ROUNDS  12
static critical_guard_t t15_cs;
static int t15_total;

static int
t15_worker(void *arg) {
    int i;
    for (i = 0; i < T15_ROUNDS; i++) {
        /* same global order R1 -> R2 everywhere: contention, never a cycle */
        dl_mutex_lock(&r1);
        dl_mutex_lock(&r2);
        critical_guard_enter(&t15_cs);
        t15_total++;
        if ((i + (int)(intptr_t)arg) % 3 == 0) {
            do_sleep(1);            /* get preempted inside the section */
        }
        critical_guard_exit(&t15_cs);
        dl_mutex_unlock(&r2);
        if (!dl_mutex_trylock(&r3)) {
            dl_mutex_lock(&r3);
        }
        dl_mutex_unlock(&r3);
        dl_mutex_unlock(&r1);
    }
    return 0;
}

static void
t15_stress(void) {
    int f = failures, v = dl_violation_count(), i, pids[T15_THREADS];
    begin("T15", "multi-round normal synchronization (5 threads x 12 rounds)");
    dl_mutex_init(&r3, "R3");
    critical_guard_init(&t15_cs, "STRESS-CS");
    t15_total = 0;
    int regs = dl_registered_count();
    for (i = 0; i < T15_THREADS; i++) {
        pids[i] = spawn(t15_worker, (void *)(intptr_t)i, "t15_worker");
    }
    for (i = 0; i < T15_THREADS; i++) {
        reap(pids[i]);
    }
    EXPECT(t15_total == T15_THREADS * T15_ROUNDS, "total %d", t15_total);
    EXPECT(dl_violation_count() == v, "no false report");
    EXPECT(dl_waiter_count() == 0 && dl_registered_count() == regs, "no leaked records");
    EXPECT(dl_mutex_owner(&r1) == NULL && dl_mutex_owner(&r2) == NULL &&
           dl_mutex_owner(&r3) == NULL && critical_guard_owner(&t15_cs) == NULL, "all free");
    EXPECT(dl_mutex_destroy(&r3) == 0, "destroy R3");
    end("T15", f);
}

/* ---------------- T17 capacity and bad parameters ---------------- */

static dl_mutex_t many[DL_MAX_LOCKS + 1];
static dl_mutex_t t17_lock;
static int t17_done;

static int
t17_waiter(void *arg) {
    dl_mutex_lock(&t17_lock);
    t17_done++;
    dl_mutex_unlock(&t17_lock);
    return 0;
}

static void
t17_bounds(void) {
    int f = failures, i, ok = 0;
    begin("T17", "capacity limits and invalid parameters");
    EXPECT(dl_mutex_init(NULL, "x") == -E_INVAL, "NULL lock");
    critical_guard_t raw;
    memset(&raw, 0, sizeof(raw));
    EXPECT(critical_guard_enter(&raw) != 0 && dl_last_report()->kind == DL_INVALID, "uninitialised guard");
    EXPECT(dl_mutex_unlock(&many[0]) != 0 && dl_last_report()->kind == DL_INVALID, "unregistered unlock");
    EXPECT(!dl_mutex_trylock(&many[0]), "unregistered trylock");

    /* registry: fill it, one more must be refused, nothing overwritten */
    int before = dl_registered_count();
    for (i = 0; i <= DL_MAX_LOCKS; i++) {
        if (dl_mutex_init(&many[i], "MANY") == 0) {
            ok++;
        }
    }
    EXPECT(ok == DL_MAX_LOCKS - before, "registered %d of %d free slots", ok, DL_MAX_LOCKS - before);
    EXPECT(dl_registered_count() == DL_MAX_LOCKS, "registry full");
    EXPECT(dl_mutex_valid(&r1) && dl_mutex_valid(&r2), "old locks still valid");
    EXPECT(dl_check_consistency() == 0, "consistent when full");
    for (i = 0; i <= DL_MAX_LOCKS; i++) {
        if (dl_mutex_valid(&many[i])) {
            dl_mutex_destroy(&many[i]);
        }
    }
    EXPECT(dl_registered_count() == before, "slots released");

    /* wait table: DL_MAX_WAITERS + 1 real threads block on one mutex */
    dl_mutex_init(&t17_lock, "CROWDED");
    int untracked = dl_untracked_count(), pids[DL_MAX_WAITERS + 1];
    t17_done = 0;
    dl_mutex_lock(&t17_lock);
    for (i = 0; i <= DL_MAX_WAITERS; i++) {
        pids[i] = spawn(t17_waiter, NULL, "t17_waiter");
    }
    for (i = 0; i <= DL_MAX_WAITERS; i++) {
        struct proc_struct *p = find_proc(pids[i]);
        while (p->state != PROC_SLEEPING) {
            do_sleep(1);
        }
    }
    EXPECT(dl_waiter_count() == DL_MAX_WAITERS, "table full: %d", dl_waiter_count());
    EXPECT(dl_untracked_count() == untracked + 1, "one wait not tracked");
    dl_mutex_unlock(&t17_lock);
    for (i = 0; i <= DL_MAX_WAITERS; i++) {
        reap(pids[i]);
    }
    EXPECT(t17_done == DL_MAX_WAITERS + 1, "every waiter got the lock: %d", t17_done);
    EXPECT(dl_waiter_count() == 0, "table drained");
    EXPECT(dl_mutex_destroy(&t17_lock) == 0, "destroy");
    end("T17", f);
}

/* ---------------- fatal scenarios (production mode) ---------------- */

static int
scenario(const char *name) {
    static const char *two[] = {"RA", "RB"}, *three[] = {"RA", "RB", "RC"};
    dl_set_test_mode(0);
    if (strcmp(name, "deadlock2") == 0) {
        ring_start(2, two);
        ring_finish(2);
    } else if (strcmp(name, "deadlock3") == 0) {
        ring_start(3, three);
        ring_finish(3);
    } else if (strcmp(name, "selflock") == 0) {
        dl_mutex_init(&r1, "R1");
        dl_mutex_lock(&r1);
        dl_mutex_lock(&r1);
    } else if (strcmp(name, "reentry") == 0) {
        critical_guard_init(&cs1, "CS1");
        critical_guard_enter(&cs1);
        critical_guard_enter(&cs1);
    } else if (strcmp(name, "conflict") == 0) {
        critical_guard_init(&t11_cs, "BROKEN-CS");
        sem_init(&t11_broken, 2);
        sem_init(&t11_inside, 0);
        t11_pid[0] = spawn(t11_worker, (void *)0, "t11_first");
        t11_pid[1] = spawn(t11_worker, (void *)1, "t11_second");
        reap(t11_pid[0]);
        reap(t11_pid[1]);
    } else if (strcmp(name, "badunlock") == 0) {
        dl_mutex_init(&r1, "R1");
        dl_mutex_unlock(&r1);
    } else {
        return 0;
    }
    return 1;
}

void
deadlock_test_run(const char *name) {
    cprintf("[LAB7-B][TEST] start '%s'\n", name);
    deadlock_init();
    failures = checks = 0;
    if (strcmp(name, "all") == 0) {
        /* the suite triggers errors on purpose: record them, do not stop */
        dl_set_test_mode(1);
        t01_register();
        t02_single();
        t03_contend();
        t04_trylock();
        t05_counting();
        t06_chain();
        t07_two();
        t08_three();
        t09_self();
        t10_reentry();
        t11_conflict();
        t11_contention();
        t12_nesting();
        t13_bad_release();
        t14_reuse();
        t15_stress();
        t17_bounds();
        cprintf("[LAB7-B][TEST] summary: %d checks, %d failures\n", checks, failures);
        cprintf("[LAB7-B][TEST] %s\n", failures == 0 ? "ALL PASS" : "SOME FAILED");
        dl_set_test_mode(0);
    } else if (strcmp(name, "contend") == 0) {
        /* non-fatal: normal blocking and hand-over, used under GDB */
        dl_set_test_mode(1);
        t01_register();
        t03_contend();
        dl_set_test_mode(0);
        cprintf("[LAB7-B][TEST] %s\n", failures == 0 ? "ALL PASS" : "SOME FAILED");
    } else if (scenario(name)) {
        /* production path: a fatal scenario must end in the monitor */
        cprintf("[LAB7-B][TEST] FAIL: scenario '%s' returned without a report\n", name);
    } else {
        cprintf("[LAB7-B][TEST] unknown scenario '%s'\n", name);
    }
}
