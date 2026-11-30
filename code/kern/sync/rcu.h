#ifndef LAB7_RCU_H
#define LAB7_RCU_H
#include <defs.h>
#include <list.h>
#include "rcu_platform.h"
/* Single-hart task-context RCU with explicit reader tokens. Nested readers
 * share the outer epoch. Reader tokens/pointers must not escape their scope.
 * GP waits may sleep; neither GP waits nor callbacks run in interrupt context. */
struct rcu_domain {
    unsigned int epoch, readers[2];
    bool waiting;
    semaphore_t gp_lock, drained, writer_lock, callback_lock;
    list_entry_t active, pending;
    void *callback_owner;
};
struct rcu_reader {
    struct rcu_domain *domain;
    void *owner;
    unsigned int depth, slot;
    list_entry_t link;
};
struct rcu_head {
    list_entry_t link;
    void (*callback)(struct rcu_head *);
    bool queued;
};
void rcu_domain_init(struct rcu_domain *);
void rcu_reader_init(struct rcu_reader *);
void rcu_head_init(struct rcu_head *);
void rcu_read_lock(struct rcu_domain *, struct rcu_reader *);
void rcu_read_unlock(struct rcu_domain *, struct rcu_reader *);
void rcu_writer_lock(struct rcu_domain *);
void rcu_writer_unlock(struct rcu_domain *);
int rcu_synchronize(struct rcu_domain *);
int rcu_retire(struct rcu_domain *, struct rcu_head *, void (*)(struct rcu_head *));
int rcu_barrier(struct rcu_domain *);
#define rcu_dereference(p) __atomic_load_n(&(p), __ATOMIC_ACQUIRE)
#define rcu_assign_pointer(p,v) __atomic_store_n(&(p),(v),__ATOMIC_RELEASE)
#endif
