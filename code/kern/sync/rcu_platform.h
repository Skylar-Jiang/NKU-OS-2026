#ifndef LAB7_RCU_PLATFORM_H
#define LAB7_RCU_PLATFORM_H
#ifdef RCU_HOST_TEST
#include <rcu_host_platform.h>
#else
#include <sem.h>
#include <sync.h>
#include <proc.h>
static inline bool rcu_irq_save(void) { return __intr_save(); }
static inline void rcu_irq_restore(bool state) { __intr_restore(state); }
static inline void *rcu_owner(void) { return current; }
#endif
#endif
