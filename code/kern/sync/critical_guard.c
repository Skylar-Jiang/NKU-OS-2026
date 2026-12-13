#include <defs.h>
#include <stdio.h>
#include <string.h>
#include <error.h>
#include <sync.h>
#include <proc.h>
#include <deadlock.h>
#include <critical_guard.h>

#define GUARD_MAGIC 0x43525354U /* "CRST" */

static bool
guard_valid(critical_guard_t *g) {
    return g != NULL && g->magic == GUARD_MAGIC;
}

static bool
owner_alive(critical_guard_t *g) {
    return g->owner != NULL && find_proc(g->owner_pid) == g->owner &&
           g->owner->state != PROC_ZOMBIE;
}

/*
 * guard_report - fill the shared report for a guard event.
 * Interrupts are disabled by the caller, so the owner fields are a
 * consistent snapshot.
 */
static dl_report_t *
guard_report(critical_guard_t *g, dl_kind_t kind, uintptr_t pc, const char *note) {
    dl_report_t *r = dl_report_begin(kind, pc);
    r->res_addr = g;
    if (guard_valid(g)) {
        r->res_id = g->serial;
        r->res_name = g->name;
        r->owner_pid = g->owner_pid;
        if (g->owner != NULL) {
            strncpy(r->owner_name, g->owner->name, PROC_NAME_LEN);
        }
        r->owner_pc = g->owner_pc;
    } else {
        r->res_name = "(guard not initialised)";
    }
    r->note = note;
    return r;
}

void
critical_guard_init(critical_guard_t *g, const char *name) {
    bool intr_flag;
    local_intr_save(intr_flag);
    memset(g, 0, sizeof(*g));       /* no state survives address reuse */
    g->name = (name != NULL) ? name : "unnamed";
    g->serial = dl_new_serial();
    g->magic = GUARD_MAGIC;
    local_intr_restore(intr_flag);
}

void
critical_guard_destroy(critical_guard_t *g) {
    bool intr_flag;
    local_intr_save(intr_flag);
    if (guard_valid(g)) {
        g->magic = 0;
        g->owner = NULL;
        g->owner_pid = 0;
    }
    local_intr_restore(intr_flag);
}

int
critical_guard_enter(critical_guard_t *g) {
    uintptr_t pc = (uintptr_t)__builtin_return_address(0);
    bool intr_flag;
    int ret = 0;
    local_intr_save(intr_flag);
    if (!guard_valid(g)) {
        ret = dl_report(guard_report(g, DL_INVALID, pc, "enter of an uninitialised critical section"));
    } else if (g->owner == NULL) {
        /* Case 1: empty -> current is the legal owner. */
        g->owner = current;
        g->owner_pid = current->pid;
        g->owner_pc = pc;
        g->entries++;
    } else if (g->owner == current) {
        /* Case 2: the owner enters again (non-reentrant section). */
        ret = dl_report(guard_report(g, DL_REENTRY, pc,
                        "thread entered a non-reentrant critical section it is already inside"));
    } else {
        /* Case 3: somebody else is still inside. The intruder is NOT
         * recorded as owner; the original owner stays in the record. */
        ret = dl_report(guard_report(g, DL_CRITICAL_CONFLICT, pc, owner_alive(g)
                        ? "two threads inside one mutually exclusive critical section"
                        : "previous owner exited without leaving the critical section"));
    }
    local_intr_restore(intr_flag);
    return ret;
}

int
critical_guard_exit(critical_guard_t *g) {
    uintptr_t pc = (uintptr_t)__builtin_return_address(0);
    bool intr_flag;
    int ret = 0;
    local_intr_save(intr_flag);
    if (!guard_valid(g)) {
        ret = dl_report(guard_report(g, DL_INVALID, pc, "exit of an uninitialised critical section"));
    } else if (g->owner == current) {
        g->owner = NULL;
        g->owner_pid = 0;
        g->owner_pc = 0;
    } else if (g->owner == NULL) {
        ret = dl_report(guard_report(g, DL_BAD_EXIT, pc, "exit of a critical section nobody is inside"));
    } else {
        ret = dl_report(guard_report(g, DL_BAD_EXIT, pc, "exit by a thread that is not inside the critical section"));
    }
    local_intr_restore(intr_flag);
    return ret;
}

struct proc_struct *
critical_guard_owner(critical_guard_t *g) {
    return guard_valid(g) ? g->owner : NULL;
}
