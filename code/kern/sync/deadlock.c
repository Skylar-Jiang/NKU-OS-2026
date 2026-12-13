#include <defs.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <error.h>
#include <sync.h>
#include <wait.h>
#include <sem.h>
#include <proc.h>
#include <deadlock.h>
#include <intr.h>
#include <kmonitor.h>

/*
 * Tracked mutexes and the thread/resource relations they produce.
 *
 *   registry[]   : every live dl_mutex_t, identified by (slot, serial)
 *   lock->owner  : the thread that holds the lock (one owner, no recursion)
 *   waiters[]    : "thread T is blocked on lock L" records
 *
 * All three are only read or written with local interrupts disabled. On the
 * single hart used by this lab that makes every update atomic with respect
 * to the scheduler; the code never blocks or schedules while interrupts are
 * disabled by this module.
 */

#define DL_MUTEX_MAGIC 0x4c4f434bU /* "LOCK" */

typedef struct {
    struct proc_struct *proc;   /* NULL: free entry */
    int pid;
    dl_mutex_t *lock;
} dl_waiter_t;

static dl_mutex_t *registry[DL_MAX_LOCKS];
static uint32_t next_serial = 1;
static int nr_registered;

static dl_waiter_t waiters[DL_MAX_WAITERS];
static int nr_waiters;
static int untracked_waits;    /* waits not recorded because waiters[] was full */

static dl_report_t last_report; /* the most recent violation */
static dl_report_t scratch;     /* built with interrupts off, never on a stack */
static int nr_violations;
static bool test_mode;          /* record and return instead of stopping */
static volatile bool in_handler;

static bool proc_alive(struct proc_struct *proc, int pid);
static dl_waiter_t *waiter_find(struct proc_struct *proc);

void
deadlock_init(void) {
    bool intr_flag;
    local_intr_save(intr_flag);
    memset(registry, 0, sizeof(registry));
    memset(waiters, 0, sizeof(waiters));
    nr_registered = nr_waiters = untracked_waits = 0;
    memset(&last_report, 0, sizeof(last_report));
    nr_violations = 0;
    test_mode = 0;
    local_intr_restore(intr_flag);
}

/* ---------------- registry ---------------- */

/* lock_registered - interrupts must be disabled by the caller */
static bool
lock_registered(dl_mutex_t *lock) {
    return lock != NULL && lock->magic == DL_MUTEX_MAGIC &&
           lock->slot >= 0 && lock->slot < DL_MAX_LOCKS &&
           registry[lock->slot] == lock;
}

/* dl_new_serial - ids shared by mutexes and critical guards, never reused */
uint32_t
dl_new_serial(void) {
    bool intr_flag;
    local_intr_save(intr_flag);
    uint32_t id = next_serial++;
    local_intr_restore(intr_flag);
    return id;
}

bool
dl_mutex_valid(dl_mutex_t *lock) {
    bool intr_flag, ok;
    local_intr_save(intr_flag);
    ok = lock_registered(lock);
    local_intr_restore(intr_flag);
    return ok;
}

/*
 * dl_mutex_init - register a new tracked mutex.
 * Re-initialising a lock that is still registered is refused, so an id can
 * never silently change while other threads use it. A lock whose memory is
 * reused after dl_mutex_destroy() gets a fresh serial and no old state.
 */
int
dl_mutex_init(dl_mutex_t *lock, const char *name) {
    if (lock == NULL) {
        cprintf("[LAB7-B][ERROR] dl_mutex_init: NULL lock\n");
        return -E_INVAL;
    }
    bool intr_flag;
    local_intr_save(intr_flag);
    if (lock_registered(lock)) {
        local_intr_restore(intr_flag);
        cprintf("[LAB7-B][ERROR] dl_mutex_init: lock #%u '%s' is already registered\n",
                lock->serial, lock->name);
        return -E_EXISTS;
    }
    int slot;
    for (slot = 0; slot < DL_MAX_LOCKS; slot++) {
        if (registry[slot] == NULL) {
            break;
        }
    }
    if (slot == DL_MAX_LOCKS) {
        local_intr_restore(intr_flag);
        lock->magic = 0;
        cprintf("[LAB7-B][ERROR] dl_mutex_init: registry full (%d locks), '%s' not tracked\n",
                DL_MAX_LOCKS, name != NULL ? name : "?");
        return -E_NO_MEM;
    }
    sem_init(&(lock->sem), 1);
    lock->name = (name != NULL) ? name : "unnamed";
    lock->owner = NULL;
    lock->owner_pid = 0;
    lock->owner_pc = 0;
    lock->slot = slot;
    lock->serial = next_serial++;
    lock->magic = DL_MUTEX_MAGIC;
    registry[slot] = lock;
    nr_registered++;
    local_intr_restore(intr_flag);
    return 0;
}

/* dl_mutex_destroy - unregister a free lock that nobody waits for. */
int
dl_mutex_destroy(dl_mutex_t *lock) {
    bool intr_flag;
    local_intr_save(intr_flag);
    if (!lock_registered(lock)) {
        local_intr_restore(intr_flag);
        cprintf("[LAB7-B][ERROR] dl_mutex_destroy: %p is not a registered lock\n", lock);
        return -E_INVAL;
    }
    if (lock->owner != NULL || !wait_queue_empty(&(lock->sem.wait_queue))) {
        local_intr_restore(intr_flag);
        cprintf("[LAB7-B][ERROR] dl_mutex_destroy: lock #%u '%s' is still in use\n",
                lock->serial, lock->name);
        return -E_BUSY;
    }
    int i;
    for (i = 0; i < DL_MAX_WAITERS; i++) {
        if (waiters[i].proc != NULL && waiters[i].lock == lock) {
            local_intr_restore(intr_flag);
            cprintf("[LAB7-B][ERROR] dl_mutex_destroy: lock #%u '%s' has a pending waiter\n",
                    lock->serial, lock->name);
            return -E_BUSY;
        }
    }
    registry[lock->slot] = NULL;
    nr_registered--;
    lock->magic = 0;
    lock->slot = -1;
    local_intr_restore(intr_flag);
    return 0;
}

/* ---------------- wait records ---------------- */

static dl_waiter_t *
waiter_find(struct proc_struct *proc) {
    int i;
    for (i = 0; i < DL_MAX_WAITERS; i++) {
        if (waiters[i].proc == proc && proc != NULL) {
            return &waiters[i];
        }
    }
    return NULL;
}

/* waiter_add - record "proc waits for lock"; returns NULL when full */
static dl_waiter_t *
waiter_add(struct proc_struct *proc, dl_mutex_t *lock) {
    dl_waiter_t *w = waiter_find(proc);
    if (w == NULL) {
        int i;
        for (i = 0; i < DL_MAX_WAITERS; i++) {
            if (waiters[i].proc == NULL) {
                w = &waiters[i];
                nr_waiters++;
                break;
            }
        }
    }
    if (w != NULL) {
        w->proc = proc;
        w->pid = proc->pid;
        w->lock = lock;
    }
    return w;
}

static void
waiter_remove(struct proc_struct *proc) {
    dl_waiter_t *w = waiter_find(proc);
    if (w != NULL) {
        w->proc = NULL;
        w->lock = NULL;
        w->pid = 0;
        nr_waiters--;
    }
}

/* proc_alive - the recorded (pointer, pid) pair still names a live thread */
static bool
proc_alive(struct proc_struct *proc, int pid) {
    return proc != NULL && find_proc(pid) == proc && proc->state != PROC_ZOMBIE;
}

static void
set_owner(dl_mutex_t *lock, struct proc_struct *proc, uintptr_t pc) {
    lock->owner = proc;
    lock->owner_pid = (proc != NULL) ? proc->pid : 0;
    lock->owner_pc = pc;
}

/* ---------------- diagnostics ---------------- */

static const char *const kind_names[] = {
    [DL_NONE] = "NONE",
    [DL_DEADLOCK] = "DEADLOCK",
    [DL_SELF_DEADLOCK] = "SELF-DEADLOCK",
    [DL_BAD_UNLOCK] = "BAD-UNLOCK",
    [DL_INVALID] = "INVALID-LOCK",
    [DL_REENTRY] = "REENTRY",
    [DL_CRITICAL_CONFLICT] = "CRITICAL-CONFLICT",
    [DL_BAD_EXIT] = "BAD-EXIT",
};

const char *
dl_kind_name(dl_kind_t kind) {
    if (kind < 0 || kind > DL_BAD_EXIT) {
        return "UNKNOWN";
    }
    return kind_names[kind];
}

static const char *
state_name(int state) {
    switch (state) {
    case PROC_UNINIT: return "uninit";
    case PROC_SLEEPING: return "sleeping";
    case PROC_RUNNABLE: return "runnable";
    case PROC_ZOMBIE: return "zombie";
    }
    return "?";
}

static void
copy_name(char *dst, struct proc_struct *proc) {
    memset(dst, 0, PROC_NAME_LEN + 1);
    if (proc != NULL) {
        strncpy(dst, proc->name, PROC_NAME_LEN);
    }
}

/* dl_report_begin - start a report about the current thread (interrupts off) */
dl_report_t *
dl_report_begin(dl_kind_t kind, uintptr_t pc) {
    dl_report_t *r = &scratch;
    memset(r, 0, sizeof(*r));
    r->kind = kind;
    r->pid = current->pid;
    copy_name(r->name, current);
    r->pc = pc;
    return r;
}

/* report_lock - copy a tracked mutex, its owner and its queued waiters */
static void
report_lock(dl_report_t *r, dl_mutex_t *lock) {
    r->res_addr = lock;
    if (!lock_registered(lock)) {
        r->res_name = "(not registered)";
        return;
    }
    r->res_id = lock->serial;
    r->res_name = lock->name;
    r->owner_pid = lock->owner_pid;
    copy_name(r->owner_name, lock->owner);
    r->owner_pc = lock->owner_pc;
    list_entry_t *head = &(lock->sem.wait_queue.wait_head), *le = head;
    while ((le = list_next(le)) != head) {
        if (r->nwaiters < DL_MAX_SHOWN) {
            r->waiter_pids[r->nwaiters] = le2wait(le, wait_link)->proc->pid;
        }
        r->nwaiters++;
    }
}

static int
held_by(struct proc_struct *proc) {
    int i, n = 0;
    for (i = 0; i < DL_MAX_LOCKS; i++) {
        if (registry[i] != NULL && registry[i]->owner == proc) {
            n++;
        }
    }
    return n;
}

/*
 * deadlock_detect - is `proc` part of a circular wait?
 *
 * Wait-for graph: an edge T -> U exists iff T has a wait record for a tracked
 * mutex L and U is L's current owner. A tracked mutex has one owner and a
 * thread waits for at most one mutex at a time, so every node has out-degree
 * at most 1 and the graph is a set of chains. A cycle that appears when
 * `proc` adds its edge must therefore pass through `proc`: following the
 * single outgoing edge from `proc` either returns to `proc` (deadlock) or
 * stops at a thread that is not waiting for a tracked mutex (no deadlock).
 *
 * Cost: O(W) steps with W <= DL_MAX_WAITERS, each step O(1) except the
 * held-lock count used for the report (O(L)). Iterative, no allocation,
 * no blocking; the caller keeps interrupts disabled so the snapshot is
 * consistent.
 */
bool
deadlock_detect(struct proc_struct *proc, dl_report_t *report) {
    bool intr_flag, found = 0;
    local_intr_save(intr_flag);
    dl_report_t *r = report;
    r->chain_len = 0;
    struct proc_struct *t = proc;
    int steps;
    for (steps = 0; steps <= DL_MAX_WAITERS; steps++) {
        dl_waiter_t *w = waiter_find(t);
        if (w == NULL) {
            break;                  /* t can still run: chain ends */
        }
        dl_mutex_t *l = w->lock;
        struct proc_struct *owner = l->owner;
        if (owner == NULL) {
            break;                  /* being handed over or released */
        }
        if (!proc_alive(owner, l->owner_pid)) {
            r->note = "owner exited while holding the mutex (abandoned lock)";
            break;                  /* permanent wait, but not a cycle */
        }
        if (r->chain_len < DL_MAX_CHAIN) {
            dl_node_t *n = &r->chain[r->chain_len];
            n->pid = t->pid;
            copy_name(n->name, t);
            n->state = t->state;
            n->held = held_by(t);
            n->waits_id = l->serial;
            n->waits_name = l->name;
        }
        r->chain_len++;
        if (owner == proc) {
            found = 1;
            break;
        }
        t = owner;
    }
    if (found) {
        int i, n = (r->chain_len < DL_MAX_CHAIN) ? r->chain_len : DL_MAX_CHAIN;
        /* node i holds the mutex that node i-1 waits for */
        for (i = 0; i < n; i++) {
            dl_node_t *prev = &r->chain[(i + n - 1) % n];
            r->chain[i].holds_id = prev->waits_id;
            r->chain[i].holds_name = prev->waits_name;
        }
        /* The four necessary conditions, checked on this snapshot:
         * - mutual exclusion: every mutex in the cycle is a single-owner
         *   binary semaphore that is currently taken;
         * - hold and wait: every thread in the cycle holds >= 1 tracked
         *   mutex while it waits for another one;
         * - no preemption: a tracked mutex can only be released by its owner
         *   (dl_mutex_unlock refuses anybody else), nothing revokes it;
         * - circular wait: the cycle found above. */
        r->mutual_exclusion = 1;
        r->hold_and_wait = 1;
        for (i = 0; i < n; i++) {
            if (r->chain[i].held < 1) {
                r->hold_and_wait = 0;
            }
        }
        r->no_preemption = 1;
        r->circular_wait = 1;
    }
    local_intr_restore(intr_flag);
    return found;
}

void
deadlock_dump(const dl_report_t *r) {
    const char *tag = (r->kind == DL_DEADLOCK || r->kind == DL_SELF_DEADLOCK) ? "DEADLOCK" :
                      (r->kind == DL_REENTRY) ? "REENTRY" :
                      (r->kind == DL_CRITICAL_CONFLICT) ? "CRITICAL-CONFLICT" : "ERROR";
    int i;
    cprintf("[LAB7-B][%s] ==================================================\n", tag);
    cprintf("[LAB7-B][%s] type      : %s\n", tag, dl_kind_name(r->kind));
    cprintf("[LAB7-B][%s] thread    : pid %d '%s', call site %p\n", tag, r->pid, r->name, (void *)r->pc);
    cprintf("[LAB7-B][%s] resource  : #%u '%s' at %p\n", tag, r->res_id,
            r->res_name != NULL ? r->res_name : "?", r->res_addr);
    if (r->owner_pid != 0) {
        cprintf("[LAB7-B][%s] owner     : pid %d '%s', acquired at %p\n", tag,
                r->owner_pid, r->owner_name, (void *)r->owner_pc);
    } else {
        cprintf("[LAB7-B][%s] owner     : none\n", tag);
    }
    if (r->nwaiters > 0) {
        cprintf("[LAB7-B][%s] waiters   :", tag);
        for (i = 0; i < r->nwaiters && i < DL_MAX_SHOWN; i++) {
            cprintf(" pid %d", r->waiter_pids[i]);
        }
        cprintf("%s\n", r->nwaiters > DL_MAX_SHOWN ? " ..." : "");
    }
    if (r->kind == DL_DEADLOCK) {
        int n = (r->chain_len < DL_MAX_CHAIN) ? r->chain_len : DL_MAX_CHAIN;
        cprintf("[LAB7-B][%s] wait-for cycle (%d threads):\n", tag, r->chain_len);
        for (i = 0; i < n; i++) {
            const dl_node_t *c = &r->chain[i];
            cprintf("[LAB7-B][%s]   pid %d '%s' [%s] holds #%u '%s' -> waits #%u '%s' (owner pid %d)\n",
                    tag, c->pid, c->name, state_name(c->state), c->holds_id, c->holds_name,
                    c->waits_id, c->waits_name, r->chain[(i + 1) % n].pid);
        }
        cprintf("[LAB7-B][%s] cycle     :", tag);
        for (i = 0; i < n; i++) {
            cprintf(" %d ->", r->chain[i].pid);
        }
        cprintf(" %d\n", r->chain[0].pid);
        cprintf("[LAB7-B][%s] conditions: mutual-exclusion=%s hold-and-wait=%s no-preemption=%s circular-wait=%s\n",
                tag, r->mutual_exclusion ? "yes" : "no", r->hold_and_wait ? "yes" : "no",
                r->no_preemption ? "yes" : "no", r->circular_wait ? "yes" : "no");
        cprintf("[LAB7-B][%s] verdict   : all four necessary conditions hold for single-owner,\n", tag);
        cprintf("[LAB7-B][%s]             non-revocable mutexes -> no thread in the cycle can proceed\n", tag);
    }
    if (r->kind == DL_REENTRY) {
        cprintf("[LAB7-B][%s] re-entry  : pid %d '%s' is already inside (entered at %p)\n",
                tag, r->owner_pid, r->owner_name, (void *)r->owner_pc);
        cprintf("[LAB7-B][%s]             and enters the same section again at %p\n", tag, (void *)r->pc);
    }
    if (r->kind == DL_CRITICAL_CONFLICT) {
        cprintf("[LAB7-B][%s] inside    : pid %d '%s' (entered at %p, has not left)\n",
                tag, r->owner_pid, r->owner_name, (void *)r->owner_pc);
        cprintf("[LAB7-B][%s] intruder  : pid %d '%s' (entering at %p)\n",
                tag, r->pid, r->name, (void *)r->pc);
        cprintf("[LAB7-B][%s] verdict   : mutual exclusion of the section is broken\n", tag);
    }
    if (r->kind == DL_SELF_DEADLOCK) {
        cprintf("[LAB7-B][%s] cycle     : %d -> %d (thread waits for a mutex it already holds)\n",
                tag, r->pid, r->pid);
    }
    if (r->note != NULL) {
        cprintf("[LAB7-B][%s] note      : %s\n", tag, r->note);
    }
    cprintf("[LAB7-B][%s] ==================================================\n", tag);
}

const dl_report_t *
dl_last_report(void) {
    return &last_report;
}

int
dl_violation_count(void) {
    return nr_violations;
}

void
dl_set_test_mode(bool on) {
    test_mode = on;
}

/*
 * deadlock_handle_violation - the production reaction to a detected error.
 *
 * The report has already been copied out of the live structures. Local
 * interrupts are switched off and stay off: the timer can no longer
 * preempt this thread, so no other thread continues on the broken path,
 * and the console is polled through SBI so kmonitor() still reads input.
 * The module keeps no sleeping lock of its own, so nothing is held across
 * the monitor. kmonitor() only returns if a command asks it to; the loop
 * keeps the faulty path from ever being resumed.
 */
void
deadlock_handle_violation(const dl_report_t *r) {
    intr_disable();
    if (in_handler) {
        cprintf("[LAB7-B][MONITOR] nested violation (%s) while handling a report, ignored\n",
                dl_kind_name(r->kind));
        while (1) {
            kmonitor(NULL);
        }
    }
    in_handler = 1;
    deadlock_dump(r);
    cprintf("[LAB7-B][MONITOR] synchronization error detected, system stopped.\n");
    cprintf("[LAB7-B][MONITOR] entering kernel monitor (try: help, kerninfo, lockinfo)\n");
    while (1) {
        kmonitor(NULL);
        cprintf("[LAB7-B][MONITOR] monitor returned; the faulty path is not resumed\n");
    }
}

/*
 * dl_report - keep a report. In the normal (production) mode this never
 * returns; in test mode the caller refuses the operation and goes on.
 */
int
dl_report(dl_report_t *r) {
    last_report = *r;
    nr_violations++;
    if (!test_mode) {
        deadlock_handle_violation(&last_report);
    }
    deadlock_dump(&last_report);
    return -E_BUSY;
}

/* dl_monitor_info - "lockinfo" command of the kernel monitor */
void
dl_monitor_info(void) {
    int i;
    cprintf("tracked mutexes: %d registered, %d blocked waiters, %d untracked waits\n",
            nr_registered, nr_waiters, untracked_waits);
    for (i = 0; i < DL_MAX_LOCKS; i++) {
        dl_mutex_t *l = registry[i];
        if (l == NULL) {
            continue;
        }
        cprintf("  #%u '%s' %p: ", l->serial, l->name, l);
        if (l->owner != NULL) {
            cprintf("owner pid %d '%s'\n", l->owner_pid, l->owner->name);
        } else {
            cprintf("free\n");
        }
    }
    for (i = 0; i < DL_MAX_WAITERS; i++) {
        dl_waiter_t *w = &waiters[i];
        if (w->proc != NULL) {
            cprintf("  wait edge: pid %d -> #%u '%s' (owner pid %d)\n",
                    w->pid, w->lock->serial, w->lock->name, w->lock->owner_pid);
        }
    }
    cprintf("violations so far: %d, last: %s\n", nr_violations, dl_kind_name(last_report.kind));
    if (last_report.kind != DL_NONE) {
        deadlock_dump(&last_report);
    }
}

/* ---------------- acquire / release ---------------- */

int
dl_mutex_lock(dl_mutex_t *lock) {
    uintptr_t pc = (uintptr_t)__builtin_return_address(0);
    bool intr_flag;
    local_intr_save(intr_flag);
    if (!lock_registered(lock)) {
        dl_report_t *r = dl_report_begin(DL_INVALID, pc);
        report_lock(r, lock);
        r->note = "dl_mutex_lock on a lock that is not initialised or was destroyed";
        dl_report(r);
        local_intr_restore(intr_flag);
        return -E_INVAL;
    }
    /* Case 1: free -> take it, no wait edge. */
    if (try_down(&(lock->sem))) {
        set_owner(lock, current, pc);
        local_intr_restore(intr_flag);
        return 0;
    }
    /* Case 3: the owner asks again for a non-recursive lock. */
    if (lock->owner == current) {
        dl_report_t *r = dl_report_begin(DL_SELF_DEADLOCK, pc);
        report_lock(r, lock);
        r->note = "non-recursive mutex locked again by its owner; blocking would never end";
        int ret = dl_report(r);
        local_intr_restore(intr_flag);
        return ret;
    }
    /* Case 2: held by another thread -> record the wait before blocking. */
    if (waiter_add(current, lock) == NULL) {
        untracked_waits++;
        cprintf("[LAB7-B][WARN] wait table full, wait of pid %d on #%u is not tracked\n",
                current->pid, lock->serial);
    } else {
        /* The new edge current -> owner may close a cycle: check now,
         * before really blocking, with interrupts still disabled. */
        dl_report_t *r = dl_report_begin(DL_DEADLOCK, pc);
        if (deadlock_detect(current, r)) {
            report_lock(r, lock);
            /* production mode stops inside dl_report() with the edge kept
             * (visible in the monitor); test mode withdraws the request */
            int ret = dl_report(r);
            waiter_remove(current);
            local_intr_restore(intr_flag);
            return ret;
        }
    }
    local_intr_restore(intr_flag);

    down(&(lock->sem));

    /* dl_mutex_unlock() handed the lock over to us (owner already set and
     * wait record already removed); just make the record exact. */
    local_intr_save(intr_flag);
    waiter_remove(current);
    set_owner(lock, current, pc);
    local_intr_restore(intr_flag);
    return 0;
}

bool
dl_mutex_trylock(dl_mutex_t *lock) {
    bool intr_flag, ok = 0;
    local_intr_save(intr_flag);
    if (lock_registered(lock) && try_down(&(lock->sem))) {
        set_owner(lock, current, (uintptr_t)__builtin_return_address(0));
        ok = 1;
    }
    /* A failed trylock never leaves a wait record behind. */
    local_intr_restore(intr_flag);
    return ok;
}

int
dl_mutex_unlock(dl_mutex_t *lock) {
    bool intr_flag;
    local_intr_save(intr_flag);
    uintptr_t pc = (uintptr_t)__builtin_return_address(0);
    if (!lock_registered(lock)) {
        dl_report_t *r = dl_report_begin(DL_INVALID, pc);
        report_lock(r, lock);
        r->note = "dl_mutex_unlock on a lock that is not initialised or was destroyed";
        dl_report(r);
        local_intr_restore(intr_flag);
        return -E_INVAL;
    }
    if (lock->owner != current) {
        /* Case 3: unlock of a free lock or by a non-owner. Nothing changes. */
        dl_report_t *r = dl_report_begin(DL_BAD_UNLOCK, pc);
        report_lock(r, lock);
        r->note = (lock->owner == NULL) ? "unlock of a mutex that is not held (double unlock)"
                                        : "unlock by a thread that does not own the mutex";
        dl_report(r);
        local_intr_restore(intr_flag);
        return -E_INVAL;
    }
    /*
     * __up() does not increment the count when somebody waits: it wakes the
     * first waiter, which then owns the lock. Record that hand-over here,
     * in the same interrupt-disabled window, so there is no moment where
     * the lock looks free while a thread is about to own it.
     */
    wait_t *w = wait_queue_first(&(lock->sem.wait_queue));
    if (w != NULL) {
        waiter_remove(w->proc);
        set_owner(lock, w->proc, 0);
    } else {
        set_owner(lock, NULL, 0);
    }
    up(&(lock->sem));
    local_intr_restore(intr_flag);
    return 0;
}

/* ---------------- queries ---------------- */

struct proc_struct *
dl_mutex_owner(dl_mutex_t *lock) {
    bool intr_flag;
    struct proc_struct *owner = NULL;
    local_intr_save(intr_flag);
    if (lock_registered(lock)) {
        owner = lock->owner;
    }
    local_intr_restore(intr_flag);
    return owner;
}

dl_mutex_t *
dl_waiting_on(struct proc_struct *proc) {
    bool intr_flag;
    local_intr_save(intr_flag);
    dl_waiter_t *w = waiter_find(proc);
    dl_mutex_t *lock = (w != NULL) ? w->lock : NULL;
    local_intr_restore(intr_flag);
    return lock;
}

int
dl_held_count(struct proc_struct *proc) {
    bool intr_flag;
    int i, n = 0;
    local_intr_save(intr_flag);
    for (i = 0; i < DL_MAX_LOCKS; i++) {
        if (registry[i] != NULL && registry[i]->owner == proc) {
            n++;
        }
    }
    local_intr_restore(intr_flag);
    return n;
}

int
dl_registered_count(void) {
    return nr_registered;
}

int
dl_waiter_count(void) {
    return nr_waiters;
}

int
dl_untracked_count(void) {
    return untracked_waits;
}

/*
 * dl_check_consistency - compare the records with the real semaphores.
 * Returns the number of inconsistencies found (0 = consistent).
 */
int
dl_check_consistency(void) {
    bool intr_flag;
    int i, bad = 0, counted = 0;
    local_intr_save(intr_flag);
    for (i = 0; i < DL_MAX_LOCKS; i++) {
        dl_mutex_t *l = registry[i];
        if (l == NULL) {
            continue;
        }
        counted++;
        if (l->magic != DL_MUTEX_MAGIC || l->slot != i) {
            cprintf("[LAB7-B][CHECK] slot %d: bad identity\n", i), bad++;
        }
        if (l->sem.value < 0 || l->sem.value > 1) {
            cprintf("[LAB7-B][CHECK] #%u: count %d out of range\n", l->serial, l->sem.value), bad++;
        }
        if (l->owner == NULL && l->sem.value != 1) {
            cprintf("[LAB7-B][CHECK] #%u: no owner but not free\n", l->serial), bad++;
        }
        if (l->owner != NULL && l->sem.value != 0) {
            cprintf("[LAB7-B][CHECK] #%u: owner pid %d but count %d\n", l->serial, l->owner_pid, l->sem.value), bad++;
        }
        if (l->owner == NULL && !wait_queue_empty(&(l->sem.wait_queue))) {
            cprintf("[LAB7-B][CHECK] #%u: free lock with queued waiters\n", l->serial), bad++;
        }
    }
    if (counted != nr_registered) {
        cprintf("[LAB7-B][CHECK] registered count %d != %d\n", nr_registered, counted), bad++;
    }
    counted = 0;
    for (i = 0; i < DL_MAX_WAITERS; i++) {
        dl_waiter_t *w = &waiters[i];
        if (w->proc == NULL) {
            continue;
        }
        counted++;
        if (!lock_registered(w->lock)) {
            cprintf("[LAB7-B][CHECK] waiter pid %d: lock not registered\n", w->pid), bad++;
        } else if (w->lock->owner == w->proc) {
            cprintf("[LAB7-B][CHECK] waiter pid %d waits for its own lock\n", w->pid), bad++;
        }
        if (!proc_alive(w->proc, w->pid)) {
            cprintf("[LAB7-B][CHECK] waiter pid %d is not alive\n", w->pid), bad++;
        }
    }
    if (counted != nr_waiters) {
        cprintf("[LAB7-B][CHECK] waiter count %d != %d\n", nr_waiters, counted), bad++;
    }
    local_intr_restore(intr_flag);
    return bad;
}
