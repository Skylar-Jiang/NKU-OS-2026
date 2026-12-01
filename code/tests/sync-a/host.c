#include <assert.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sched.h>
#include <unistd.h>
#include <errno.h>

typedef struct { sem_t host; } semaphore_t;
static void kernel_sem_init(semaphore_t *s, int n) { assert(sem_init(&s->host,0,n)==0); }
#define sem_init kernel_sem_init
static void down(semaphore_t *s) { int r; do { r=sem_wait(&s->host); } while(r<0&&errno==EINTR); assert(r==0); }
static void up(semaphore_t *s) { assert(sem_post(&s->host)==0); }
#define kmalloc malloc
#define kfree free
typedef struct monitor monitor_t;
typedef struct { semaphore_t sem; int count; monitor_t *owner; } condvar_t;
struct monitor { semaphore_t mutex,next; int next_count; condvar_t *cv; };
static void cond_signal(condvar_t *);
#define N 5
#define LEFT (i-1+N)%N
#define RIGHT (i+1)%N
#define THINKING 0
#define HUNGRY 1
#define EATING 2
int state_condvar[N], state_sema[N];
monitor_t mt,*mtp=&mt;
semaphore_t mutex,s[N];
#include "build/production.inc"

static void leave(monitor_t *m) { if(m->next_count>0) up(&m->next); else up(&m->mutex); }
static void dispose(monitor_t *m,int n) {
    assert(m->next_count==0);
    for(int i=0;i<n;i++){ assert(m->cv[i].count==0);sem_destroy(&m->cv[i].sem.host); }
    sem_destroy(&m->mutex.host);sem_destroy(&m->next.host);monitor_free(m,n);
}
static void start(pthread_t *t,void *(*fn)(void *),intptr_t arg) {assert(pthread_create(t,NULL,fn,(void *)arg)==0);}
static void join(pthread_t t) {assert(pthread_join(t,NULL)==0);}
static monitor_t cm;
static semaphore_t ready;
static int awake,phase,turn;
static void *waiter(void *unused) {
    (void)unused;down(&cm.mutex);up(&ready);cond_wait(&cm.cv[0]);awake++;leave(&cm);return NULL;
}
static void *handoff(void *unused) {
    (void)unused;down(&cm.mutex);up(&ready);cond_wait(&cm.cv[0]);
    phase=1;cond_wait(&cm.cv[1]);assert(phase==2);phase=3;leave(&cm);return NULL;
}
static void *alternate(void *arg) {
    int me=(intptr_t)arg;
    for(int n=0;n<1000;n++) {
        down(&cm.mutex);while(turn!=me)cond_wait(&cm.cv[me]);
        phase++;turn=1-me;cond_signal(&cm.cv[1-me]);leave(&cm);
    }return NULL;
}
static void no_neighbours(int *state) {for(int i=0;i<N;i++)assert(state[i]!=EATING||state[(i+1)%N]!=EATING);}
static int meals[N];
static void *diner(void *arg) {
    int i=(intptr_t)arg;
    for(int n=0;n<1000;n++) {
        phi_take_forks_condvar(i);
        down(&mt.mutex);assert(state_condvar[i]==EATING);no_neighbours(state_condvar);leave(&mt);
        sched_yield();phi_put_forks_condvar(i);meals[i]++;sched_yield();
    }return NULL;
}
static void *sema_diner(void *arg) {
    int i=(intptr_t)arg;
    for(int n=0;n<1000;n++) {
        phi_take_forks_sema(i);down(&mutex);assert(state_sema[i]==EATING);no_neighbours(state_sema);up(&mutex);
        sched_yield();phi_put_forks_sema(i);meals[i]++;sched_yield();
    }return NULL;
}
int main(void) {
    alarm(30);pthread_t t[N];
    monitor_init(&cm,1);down(&cm.mutex);cond_signal(&cm.cv[0]);
    int value=-1;assert(sem_getvalue(&cm.cv[0].sem.host,&value)==0&&value==0);
    assert(cm.cv[0].count==0&&cm.next_count==0);leave(&cm);dispose(&cm,1);
    puts("PASS empty signal leaves no stored notification");
    monitor_init(&cm,1);sem_init(&ready,0);awake=0;
    for(int i=0;i<3;i++)start(&t[i],waiter,0);
    for(int i=0;i<3;i++)down(&ready);
    down(&cm.mutex);assert(cm.cv[0].count==3);
    for(int i=1;i<=3;i++){cond_signal(&cm.cv[0]);assert(awake==i&&cm.cv[0].count==3-i&&cm.next_count==0);}
    leave(&cm);for(int i=0;i<3;i++)join(t[i]);dispose(&cm,1);sem_destroy(&ready.host);
    puts("PASS three waiters; each signal wakes exactly one");
    monitor_init(&cm,2);sem_init(&ready,0);phase=0;start(&t[0],handoff,0);down(&ready);down(&cm.mutex);
    cond_signal(&cm.cv[0]);assert(phase==1&&cm.cv[1].count==1);phase=2;
    cond_signal(&cm.cv[1]);assert(phase==3);leave(&cm);join(t[0]);dispose(&cm,2);sem_destroy(&ready.host);
    puts("PASS Hoare handoff; rewaiting returns ownership to signaler");
    monitor_init(&cm,2);phase=turn=0;start(&t[0],alternate,0);start(&t[1],alternate,1);
    join(t[0]);join(t[1]);assert(phase==2000);dispose(&cm,2);
    puts("PASS two condition variables alternate for 2000 operations");
    monitor_init(&mt,N);
    for(int a=0;a<3;a++)for(int b=0;b<3;b++)for(int c=0;c<3;c++) {
        for(int i=0;i<N;i++)state_condvar[i]=THINKING;
        state_condvar[0]=a;state_condvar[4]=b;state_condvar[1]=c;down(&mt.mutex);
        phi_test_condvar(0);assert(state_condvar[0]==((a==HUNGRY&&b!=EATING&&c!=EATING)?EATING:a));leave(&mt);
    }dispose(&mt,N);puts("PASS all 27 local philosopher state combinations");
    for(int round=0;round<4;round++) {
        monitor_init(&mt,N);for(int i=0;i<N;i++){state_condvar[i]=THINKING;meals[i]=0;}
        for(int i=0;i<N;i++)start(&t[i],diner,i);
        for(int i=0;i<N;i++)join(t[i]);
        for(int i=0;i<N;i++)assert(meals[i]==1000&&state_condvar[i]==THINKING);
        dispose(&mt,N);
    }puts("PASS five concurrent philosophers; 20000 meals; no adjacent eaters");
    sem_init(&mutex,1);for(int i=0;i<N;i++){state_sema[i]=THINKING;meals[i]=0;sem_init(&s[i],0);}
    for(int i=0;i<N;i++)start(&t[i],sema_diner,i);
    for(int i=0;i<N;i++)join(t[i]);
    for(int i=0;i<N;i++){assert(meals[i]==1000&&state_sema[i]==THINKING);sem_destroy(&s[i].host);}
    sem_destroy(&mutex.host);puts("PASS original semaphore philosophers; 5000 meals");
    puts("SUMMARY checks=7 failed=0");return 0;
}
