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
        t14_reuse();
        cprintf("[LAB7-B][TEST] summary: %d checks, %d failures\n", checks, failures);
        cprintf("[LAB7-B][TEST] %s\n", failures == 0 ? "ALL PASS" : "SOME FAILED");
    } else {
        cprintf("[LAB7-B][TEST] unknown scenario '%s'\n", name);
    }
}
