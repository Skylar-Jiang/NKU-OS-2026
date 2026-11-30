#include <rcu.h>
#include <error.h>
#include "tools.h"
struct item {int a,b;struct rcu_head head;};
static struct rcu_domain d;
static struct item *shared;
static semaphore_t entered,release_old,release_new,done;
static int reclaimed,stop,errors;
static void reclaim(struct rcu_head *h){struct item*p=to_struct(h,struct item,head);__atomic_add_fetch(&reclaimed,1,__ATOMIC_SEQ_CST);test_free(p);}
static struct item *make(int n){struct item*p=test_alloc(sizeof(*p));p->a=n;p->b=~n;rcu_head_init(&p->head);return p;}
static void *reader(void *arg){struct rcu_reader r;rcu_reader_init(&r);rcu_read_lock(&d,&r);struct item*p=rcu_dereference(shared);up(&entered);down(arg);if(p->b!=~p->a)__atomic_add_fetch(&errors,1,__ATOMIC_SEQ_CST);rcu_read_unlock(&d,&r);return NULL;}
static void *barrier(void *unused){(void)unused;if(rcu_barrier(&d))__atomic_add_fetch(&errors,1,__ATOMIC_SEQ_CST);up(&done);return NULL;}
static void *stress_reader(void *unused){(void)unused;struct rcu_reader r;rcu_reader_init(&r);while(!__atomic_load_n(&stop,__ATOMIC_ACQUIRE)){rcu_read_lock(&d,&r);struct item*p=rcu_dereference(shared);if(p&&p->b!=~p->a)__atomic_add_fetch(&errors,1,__ATOMIC_SEQ_CST);rcu_read_unlock(&d,&r);}return NULL;}
static void *stress_writer(void *arg){unsigned long offset=(unsigned long)arg;for(int i=0;i<500;i++){struct item*fresh=make((int)offset+i);rcu_writer_lock(&d);struct item*old=rcu_dereference(shared);rcu_assign_pointer(shared,fresh);rcu_retire(&d,&old->head,reclaim);rcu_writer_unlock(&d);if(i%17==0)rcu_barrier(&d);}return NULL;}
int main(void){
 rcu_domain_init(&d);sem_init(&entered,0);sem_init(&release_old,0);sem_init(&release_new,0);sem_init(&done,0);
 check(rcu_synchronize(&d)==0,"empty grace period");check(rcu_barrier(&d)==0,"empty callback queue");
 struct rcu_reader r;rcu_reader_init(&r);rcu_read_lock(&d,&r);rcu_read_lock(&d,&r);
 check(r.depth==2&&d.readers[r.slot]==1,"nested token counts one reader");
 check(rcu_synchronize(&d)==-E_INVAL,"reject grace period inside own read section");
 struct item *old=make(1);rcu_assign_pointer(shared,old);
 check(rcu_retire(&d,&old->head,reclaim)==0,"retire object");
 check(rcu_retire(&d,&old->head,reclaim)==-E_INVAL,"reject duplicate callback");
 check(rcu_barrier(&d)==-E_INVAL&&reclaimed==0,"invalid barrier leaves object pending");
 rcu_read_unlock(&d,&r);check(d.readers[r.slot]==1,"inner unlock preserves protection");rcu_read_unlock(&d,&r);
 rcu_assign_pointer(shared,NULL);check(rcu_barrier(&d)==0&&reclaimed==1,"callback after outer unlock");
 old=make(2);rcu_assign_pointer(shared,old);void*t=test_start(reader,&release_old);down(&entered);
 struct item *fresh=make(3);rcu_writer_lock(&d);rcu_assign_pointer(shared,fresh);rcu_retire(&d,&old->head,reclaim);rcu_writer_unlock(&d);
 check(reclaimed==1,"publish does not reclaim active old reader");
 void*g=test_start(barrier,NULL);void*g2=test_start(barrier,NULL);int waiting=0;
 for(int i=0;i<1000&&!waiting;i++){bool irq=rcu_irq_save();waiting=d.waiting;rcu_irq_restore(irq);if(!waiting)test_pause();}
 check(waiting,"grace period actually waits for old reader");
 void*n=test_start(reader,&release_new);down(&entered);up(&release_old);down(&done);down(&done);
 check(reclaimed==2,"old object reclaimed while new generation reader remains");
 up(&release_new);test_join(t);test_join(n);test_join(g);test_join(g2);
 check(errors==0,"both generations see complete immutable versions");
 void*r1=test_start(stress_reader,NULL),*r2=test_start(stress_reader,NULL);
 void*w1=test_start(stress_writer,(void*)0UL),*w2=test_start(stress_writer,(void*)1000UL);test_join(w1);test_join(w2);
 __atomic_store_n(&stop,1,__ATOMIC_RELEASE);test_join(r1);test_join(r2);old=rcu_dereference(shared);rcu_assign_pointer(shared,NULL);rcu_retire(&d,&old->head,reclaim);rcu_barrier(&d);
 check(reclaimed==1003,"two writers / 1000 updates reclaim every version exactly once");
 check(errors==0,"concurrent readers never see torn or freed objects");
 check(list_empty(&d.active)&&list_empty(&d.pending)&&d.readers[0]==0&&d.readers[1]==0,"all reader and callback state drained");
 return finish();
}
