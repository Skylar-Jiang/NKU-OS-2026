#ifndef __KERN_SYNC_DEADLOCK_H__
#define __KERN_SYNC_DEADLOCK_H__

#include <defs.h>
#include <sem.h>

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
int dl_check_consistency(void);

#endif /* !__KERN_SYNC_DEADLOCK_H__ */
