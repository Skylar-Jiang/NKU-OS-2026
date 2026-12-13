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

void
deadlock_test_run(const char *name) {
    cprintf("[LAB7-B][TEST] start '%s'\n", name);
    deadlock_init();
    failures = checks = 0;
    if (strcmp(name, "all") == 0) {
        t01_register();
        t02_single();
        t03_contend();
        t04_trylock();
        t05_counting();
        t06_chain();
        t07_two();
        t08_three();
        t09_self();
        t14_reuse();
        cprintf("[LAB7-B][TEST] summary: %d checks, %d failures\n", checks, failures);
        cprintf("[LAB7-B][TEST] %s\n", failures == 0 ? "ALL PASS" : "SOME FAILED");
    } else {
        cprintf("[LAB7-B][TEST] unknown scenario '%s'\n", name);
    }
}
