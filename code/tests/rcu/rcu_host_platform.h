#ifndef RCU_HOST_PLATFORM_H
#define RCU_HOST_PLATFORM_H
typedef struct {void *state;} semaphore_t;
void sem_init(semaphore_t *,int);
void down(semaphore_t *);
void up(semaphore_t *);
bool rcu_irq_save(void);
void rcu_irq_restore(bool);
void *rcu_owner(void);
#endif
