#ifndef __KERN_SYNC_CRITICAL_GUARD_H__
#define __KERN_SYNC_CRITICAL_GUARD_H__

#include <defs.h>

/*
 * Lab7 Challenge 1: critical-section occupancy checker.
 *
 * A critical_guard_t marks one non-reentrant, mutually exclusive critical
 * section. critical_guard_enter()/exit() are placed right after the code
 * that is supposed to provide mutual exclusion (a lock, a semaphore, a
 * monitor) and right before it is released. The guard never blocks and
 * never serialises anything itself: it only observes who is inside, so a
 * broken lock is exposed instead of being hidden.
 *
 *   - same thread enters again while inside      -> DL_REENTRY
 *   - another thread enters while one is inside  -> DL_CRITICAL_CONFLICT
 *   - exit by a non-owner / of an empty section  -> DL_BAD_EXIT
 *
 * Waiting for the lock in front of the section is not "being inside", so
 * normal lock contention is never reported. Different guards nest freely.
 * Sections that are meant to be re-entered must not use a guard.
 */

struct proc_struct;

typedef struct critical_guard {
    uint32_t magic;
    uint32_t serial;            /* unique id, shared counter with dl_mutex */
    const char *name;
    struct proc_struct *owner;  /* thread inside, NULL when empty */
    int owner_pid;
    uintptr_t owner_pc;         /* where the owner entered */
    unsigned int entries;       /* successful entries (statistics) */
} critical_guard_t;

void critical_guard_init(critical_guard_t *guard, const char *name);
int critical_guard_enter(critical_guard_t *guard);
int critical_guard_exit(critical_guard_t *guard);
struct proc_struct *critical_guard_owner(critical_guard_t *guard);
void critical_guard_destroy(critical_guard_t *guard);

#endif /* !__KERN_SYNC_CRITICAL_GUARD_H__ */
