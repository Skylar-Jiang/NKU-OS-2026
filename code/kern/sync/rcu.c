/* LAB7 Challenge 2, 2411788. Two reader generations, serialized grace
 * periods, deferred callbacks. This is a UP teaching design, not Linux RCU. */
#include "rcu.h"
#include <assert.h>
#include <error.h>
void rcu_domain_init(struct rcu_domain *d) {
    d->epoch=0;d->readers[0]=d->readers[1]=0;d->waiting=0;
    sem_init(&d->gp_lock,1);sem_init(&d->drained,0);sem_init(&d->writer_lock,1);sem_init(&d->callback_lock,1);d->callback_owner=NULL;
    list_init(&d->active);list_init(&d->pending);
}
void rcu_reader_init(struct rcu_reader *r) {
    r->domain=NULL;r->owner=NULL;r->depth=0;r->slot=0;list_init(&r->link);
}
void rcu_head_init(struct rcu_head *h) {list_init(&h->link);h->callback=NULL;h->queued=0;}
void rcu_read_lock(struct rcu_domain *d,struct rcu_reader *r) {
    bool irq=rcu_irq_save();
    assert(r->depth!=~0U);
    if(r->depth) {assert(r->domain==d&&r->owner==rcu_owner());r->depth++;}
    else {
        r->domain=d;r->owner=rcu_owner();r->depth=1;r->slot=d->epoch&1;
        assert(d->readers[r->slot]!=~0U);d->readers[r->slot]++;
        list_add_before(&d->active,&r->link);
    }
    rcu_irq_restore(irq);
}
void rcu_read_unlock(struct rcu_domain *d,struct rcu_reader *r) {
    bool irq=rcu_irq_save();
    assert(r->depth&&r->domain==d&&r->owner==rcu_owner());
    if(--r->depth==0) {
        assert(d->readers[r->slot]);d->readers[r->slot]--;
        list_del_init(&r->link);r->domain=NULL;r->owner=NULL;
        if(d->waiting&&d->readers[r->slot]==0&&r->slot!= (d->epoch&1)) {
            d->waiting=0;up(&d->drained);
        }
    }
    rcu_irq_restore(irq);
}
void rcu_writer_lock(struct rcu_domain *d) {down(&d->writer_lock);}
void rcu_writer_unlock(struct rcu_domain *d) {up(&d->writer_lock);}
static bool own_reader(struct rcu_domain *d) {
    list_entry_t *p=&d->active;
    while((p=list_next(p))!=&d->active)
        if(to_struct(p,struct rcu_reader,link)->owner==rcu_owner())return 1;
    return 0;
}
int rcu_synchronize(struct rcu_domain *d) {
    bool irq=rcu_irq_save();bool own=own_reader(d);rcu_irq_restore(irq);
    if(own)return -E_INVAL; /* Waiting for oneself would deadlock. */
    down(&d->gp_lock);
    irq=rcu_irq_save();unsigned int old=d->epoch&1;d->epoch^=1;
    while(d->readers[old]) {
        d->waiting=1;rcu_irq_restore(irq);
        down(&d->drained);irq=rcu_irq_save();
    }
    rcu_irq_restore(irq);up(&d->gp_lock);return 0;
}
int rcu_retire(struct rcu_domain *d,struct rcu_head *h,void (*fn)(struct rcu_head *)) {
    if(!fn)return -E_INVAL;
    bool irq=rcu_irq_save();
    if(h->queued){rcu_irq_restore(irq);return -E_INVAL;}
    h->callback=fn;h->queued=1;list_add_before(&d->pending,&h->link);
    rcu_irq_restore(irq);return 0;
}
int rcu_barrier(struct rcu_domain *d) {
    list_entry_t batch;list_init(&batch);
    bool irq=rcu_irq_save();
    if(own_reader(d)||d->callback_owner==rcu_owner()){rcu_irq_restore(irq);return -E_INVAL;}
    rcu_irq_restore(irq);down(&d->callback_lock);irq=rcu_irq_save();
    d->callback_owner=rcu_owner();
    while(!list_empty(&d->pending)) {
        list_entry_t *p=list_next(&d->pending);list_del_init(p);list_add_before(&batch,p);
    }
    rcu_irq_restore(irq);
    if(!list_empty(&batch)){int ret=rcu_synchronize(d);assert(ret==0);}
    while(!list_empty(&batch)) {
        struct rcu_head *h=to_struct(list_next(&batch),struct rcu_head,link);
        irq=rcu_irq_save();list_del_init(&h->link);h->queued=0;
        void (*fn)(struct rcu_head *)=h->callback;rcu_irq_restore(irq);
        fn(h); /* may free h; never access it again */
    }
    irq=rcu_irq_save();d->callback_owner=NULL;rcu_irq_restore(irq);
    up(&d->callback_lock);return 0;
}
