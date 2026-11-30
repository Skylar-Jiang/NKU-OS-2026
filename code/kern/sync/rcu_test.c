/* Optional kernel test entry; called only by the private test overlay. */
#include <rcu.h>
#include <rcu_test.h>
#include <proc.h>
#include <sched.h>
#include <kmalloc.h>
#include <stdio.h>
#include <assert.h>
struct object {int value,check;struct rcu_head head;};
static struct rcu_domain domain;
static struct object *published;
static semaphore_t entered,old_release,new_release,completed;
static volatile int freed,stop,errors;
static void release_object(struct rcu_head *h){struct object*p=to_struct(h,struct object,head);freed++;kfree(p);}
static struct object *new_object(int n){struct object*p=kmalloc(sizeof(*p));assert(p);p->value=n;p->check=~n;rcu_head_init(&p->head);return p;}
static int reader(void *gate){struct rcu_reader r;rcu_reader_init(&r);rcu_read_lock(&domain,&r);struct object*p=rcu_dereference(published);up(&entered);down(gate);if(p->check!=~p->value)errors++;rcu_read_unlock(&domain,&r);return 0;}
static int writer(void *unused){(void)unused;assert(rcu_barrier(&domain)==0);up(&completed);return 0;}
static int stress_reader(void *unused){(void)unused;struct rcu_reader r;rcu_reader_init(&r);while(!stop){rcu_read_lock(&domain,&r);struct object*p=rcu_dereference(published);schedule();if(p->check!=~p->value)errors++;rcu_read_unlock(&domain,&r);schedule();}return 0;}
void rcu_test_run(void){
 rcu_domain_init(&domain);sem_init(&entered,0);sem_init(&old_release,0);sem_init(&new_release,0);sem_init(&completed,0);
 assert(rcu_synchronize(&domain)==0);assert(rcu_barrier(&domain)==0);
 struct object*old=new_object(2);rcu_assign_pointer(published,old);
 int rpid=kernel_thread(reader,&old_release,0);assert(rpid>0);down(&entered);
 struct object*fresh=new_object(3);rcu_writer_lock(&domain);rcu_assign_pointer(published,fresh);assert(rcu_retire(&domain,&old->head,release_object)==0);rcu_writer_unlock(&domain);
 assert(freed==0);cprintf("RCU: published new version while old reader holds old object\n");
 int wpid=kernel_thread(writer,NULL,0);assert(wpid>0);while(!domain.waiting)schedule();
 assert(freed==0);cprintf("RCU: grace period blocked, old object not reclaimed\n");
 int npid=kernel_thread(reader,&new_release,0);assert(npid>0);down(&entered);up(&old_release);down(&completed);
 assert(freed==1);cprintf("RCU: old object reclaimed; new-generation reader still active\n");
 up(&new_release);assert(do_wait(rpid,NULL)==0);assert(do_wait(npid,NULL)==0);assert(do_wait(wpid,NULL)==0);
 int s1=kernel_thread(stress_reader,NULL,0),s2=kernel_thread(stress_reader,NULL,0);assert(s1>0&&s2>0);
 for(int i=0;i<100;i++){fresh=new_object(i);rcu_writer_lock(&domain);old=rcu_dereference(published);rcu_assign_pointer(published,fresh);assert(rcu_retire(&domain,&old->head,release_object)==0);rcu_writer_unlock(&domain);if(i%7==0)assert(rcu_barrier(&domain)==0);schedule();}
 stop=1;assert(do_wait(s1,NULL)==0);assert(do_wait(s2,NULL)==0);old=rcu_dereference(published);rcu_assign_pointer(published,NULL);rcu_retire(&domain,&old->head,release_object);assert(rcu_barrier(&domain)==0);
 assert(freed==102&&errors==0&&list_empty(&domain.active)&&list_empty(&domain.pending));
 cprintf("RCU: 100 updates, 102 objects reclaimed, no inconsistent readers\n");
 cprintf("RCU KERNEL TEST PASS\n");
}
