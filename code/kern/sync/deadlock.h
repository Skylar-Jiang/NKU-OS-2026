#ifndef __KERN_SYNC_DEADLOCK_H__
#define __KERN_SYNC_DEADLOCK_H__

#include <defs.h>
#include <sem.h>
#include <proc.h>

/*
 * Lab7 Challenge 1: tracked (monitored) mutexes.
 *
 * A dl_mutex_t is a binary semaphore with an explicit, unique owner. Only
 * these objects take part in deadlock detection: plain counting semaphores,
 * the semaphores inside condition variables/monitors and the RCU code are
 * never treated as owned resources.
 *
 * Scope: uCore runs on one hart here (QEMU virt without -smp). The tracking
 * metadata is protected by disabling local interrupts for a few instructions;
 * this is NOT an SMP-safe design.
 */

struct proc_struct;

#define DL_MAX_LOCKS    64      /* registered tracked mutexes */
#define DL_MAX_WAITERS  64      /* threads blocked on tracked mutexes */
#define DL_NAME_LEN     23

typedef struct dl_mutex {
    semaphore_t sem;            /* the real lock: value 1 = free */
    uint32_t magic;             /* DL_MUTEX_MAGIC while registered */
    int slot;                   /* index in the registry */
    uint32_t serial;            /* unique id, never reused */
    const char *name;
    struct proc_struct *owner;  /* NULL when free */
    int owner_pid;              /* owner's pid, checked against find_proc() */
    uintptr_t owner_pc;         /* caller that acquired it (diagnostics) */
} dl_mutex_t;

/* ---------------- diagnostics ---------------- */

typedef enum {
    DL_NONE = 0,
    DL_DEADLOCK,            /* circular wait among tracked mutexes */
    DL_SELF_DEADLOCK,       /* owner locks its own non-recursive mutex again */
    DL_BAD_UNLOCK,          /* unlock of a free mutex or by a non-owner */
    DL_INVALID,             /* unregistered or destroyed mutex used */
    DL_REENTRY,             /* same thread enters a critical section twice */
    DL_CRITICAL_CONFLICT,   /* two threads inside one critical section */
    DL_BAD_EXIT,            /* exit of a free section or by a non-owner */
} dl_kind_t;

#define DL_MAX_CHAIN    16
#define DL_MAX_SHOWN    8

/* one thread of a wait-for chain: it holds `holds` and waits for `waits` */
typedef struct {
    int pid;
    char name[PROC_NAME_LEN + 1];
    int state;
    int held;                       /* tracked mutexes held right now */
    uint32_t holds_id, waits_id;
    const char *holds_name, *waits_name;
} dl_node_t;

typedef struct {
    dl_kind_t kind;
    /* the thread that triggered the detection */
    int pid;
    char name[PROC_NAME_LEN + 1];
    uintptr_t pc;                   /* its call site */
    /* the resource involved */
    const void *res_addr;
    uint32_t res_id;
    const char *res_name;
    int owner_pid;
    char owner_name[PROC_NAME_LEN + 1];
    uintptr_t owner_pc;             /* where the owner acquired/entered it */
    int nwaiters;
    int waiter_pids[DL_MAX_SHOWN];
    /* DL_DEADLOCK: the cycle, chain[0] is the requesting thread */
    int chain_len;
    dl_node_t chain[DL_MAX_CHAIN];
    bool mutual_exclusion, hold_and_wait, no_preemption, circular_wait;
    const char *note;
} dl_report_t;

const char *dl_kind_name(dl_kind_t kind);
bool deadlock_detect(struct proc_struct *proc, dl_report_t *report);
void deadlock_dump(const dl_report_t *report);
const dl_report_t *dl_last_report(void);
dl_report_t *dl_report_begin(dl_kind_t kind, uintptr_t pc);
int dl_report(dl_report_t *report);
uint32_t dl_new_serial(void);

/* reaction: production mode prints the report and enters kmonitor() for
 * good; test mode only records it so one boot can check many cases */
void deadlock_handle_violation(const dl_report_t *report) __attribute__((noreturn));
void dl_set_test_mode(bool on);
void dl_monitor_info(void);
int dl_violation_count(void);

/* module */
void deadlock_init(void);

/* lifecycle */
int dl_mutex_init(dl_mutex_t *lock, const char *name);
int dl_mutex_destroy(dl_mutex_t *lock);

/* acquire / release (return 0 on success, negative error otherwise) */
int dl_mutex_lock(dl_mutex_t *lock);
bool dl_mutex_trylock(dl_mutex_t *lock);
int dl_mutex_unlock(dl_mutex_t *lock);

/* queries (diagnostics and tests) */
struct proc_struct *dl_mutex_owner(dl_mutex_t *lock);
bool dl_mutex_valid(dl_mutex_t *lock);
dl_mutex_t *dl_waiting_on(struct proc_struct *proc);
int dl_held_count(struct proc_struct *proc);
int dl_registered_count(void);
int dl_waiter_count(void);
int dl_untracked_count(void);
int dl_check_consistency(void);

#endif /* !__KERN_SYNC_DEADLOCK_H__ */
