#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <stdarg.h>
typedef struct {void *state;} semaphore_t;
struct sem {pthread_mutex_t m;pthread_cond_t c;int n;struct sem *next;};
static struct sem *allocated;
static pthread_mutex_t irq=PTHREAD_MUTEX_INITIALIZER;
static _Thread_local int depth;
static _Thread_local char owner;
static int checks,failed;
long long rcu_irq_save(void){if(depth++==0)pthread_mutex_lock(&irq);return 1;}
void rcu_irq_restore(long long unused){(void)unused;if(--depth==0)pthread_mutex_unlock(&irq);}
void *rcu_owner(void){return &owner;}
void sem_init(semaphore_t *s,int n){struct sem *p=calloc(1,sizeof(*p));if(!p)abort();pthread_mutex_init(&p->m,NULL);pthread_cond_init(&p->c,NULL);p->n=n;p->next=allocated;allocated=p;s->state=p;}
void down(semaphore_t *s){struct sem *p=s->state;pthread_mutex_lock(&p->m);while(!p->n)pthread_cond_wait(&p->c,&p->m);p->n--;pthread_mutex_unlock(&p->m);}
void up(semaphore_t *s){struct sem *p=s->state;pthread_mutex_lock(&p->m);p->n++;pthread_cond_signal(&p->c);pthread_mutex_unlock(&p->m);}
void check(int ok,const char *name){checks++;failed+=!ok;printf("%s %s\n",ok?"PASS":"FAIL",name);}
void *test_start(void *(*fn)(void *),void *arg){pthread_t *p=malloc(sizeof(*p));if(pthread_create(p,NULL,fn,arg))abort();return p;}
void test_join(void *p){pthread_join(*(pthread_t*)p,NULL);free(p);}
void test_pause(void){usleep(1000);}
void *test_alloc(unsigned long n){void *p=malloc(n);if(!p)abort();return p;}
void test_free(void *p){free(p);}
void __attribute__((noreturn)) __panic(const char *f,int line,const char *fmt,...){fprintf(stderr,"PANIC %s:%d %s\n",f,line,fmt);abort();}
int finish(void){printf("SUMMARY checks=%d failed=%d\n",checks,failed);while(allocated){struct sem*p=allocated;allocated=p->next;pthread_cond_destroy(&p->c);pthread_mutex_destroy(&p->m);free(p);}return failed?1:0;}
