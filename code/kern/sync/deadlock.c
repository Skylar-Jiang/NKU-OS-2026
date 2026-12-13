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

void
deadlock_init(void) {
    bool intr_flag;
    local_intr_save(intr_flag);
    memset(registry, 0, sizeof(registry));
    memset(waiters, 0, sizeof(waiters));
    nr_registered = nr_waiters = untracked_waits = 0;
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

/* ---------------- acquire / release ---------------- */

int
dl_mutex_lock(dl_mutex_t *lock) {
    uintptr_t pc = (uintptr_t)__builtin_return_address(0);
    bool intr_flag;
    local_intr_save(intr_flag);
    if (!lock_registered(lock)) {
        local_intr_restore(intr_flag);
        cprintf("[LAB7-B][ERROR] dl_mutex_lock: %p is not a registered lock\n", lock);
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
        local_intr_restore(intr_flag);
        cprintf("[LAB7-B][ERROR] pid %d re-locks non-recursive lock #%u '%s'\n",
                current->pid, lock->serial, lock->name);
        return -E_BUSY;
    }
    /* Case 2: held by another thread -> record the wait before blocking. */
    if (waiter_add(current, lock) == NULL) {
        untracked_waits++;
        cprintf("[LAB7-B][WARN] wait table full, wait of pid %d on #%u is not tracked\n",
                current->pid, lock->serial);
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
    if (!lock_registered(lock)) {
        local_intr_restore(intr_flag);
        cprintf("[LAB7-B][ERROR] dl_mutex_unlock: %p is not a registered lock\n", lock);
        return -E_INVAL;
    }
    if (lock->owner != current) {
        /* Case 3: unlock of a free lock or by a non-owner. Nothing changes. */
        local_intr_restore(intr_flag);
        cprintf("[LAB7-B][ERROR] pid %d unlocks lock #%u '%s' owned by pid %d\n",
                current->pid, lock->serial, lock->name, lock->owner_pid);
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
