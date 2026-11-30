#include <proc.h>
#include <fs.h>
#include <string.h>
#include <error.h>
#include <unistd.h>
#include <assert.h>
void *test_alloc(unsigned long);void test_free(void *);void check(int,const char *);int finish(void);
struct mm_struct {void *pgdir;int refs;};
struct proc_struct *current,*idleproc,*initproc;
list_entry_t proc_list;
static int nr_process,pcb_fail,stack_fail,files_fail,dup_fail,mm_fail,pgdir_fail,map_fail,switched,flushed,irqs=1;
static uintptr_t boot_pgdir_pa=0x80001000,loaded_pgdir;
static struct proc_struct *last;
#define SSTATUS_SPP 0x100
#define PADDR(p) ((uintptr_t)(p))
#define local_intr_save(f) do{f=irqs;irqs=0;}while(0)
#define local_intr_restore(f) do{irqs=f;}while(0)
static void lsatp(uintptr_t p){loaded_pgdir=p;}
static void flush_tlb(void){flushed++;}
static void switch_to(struct context *a,struct context*b){(void)a;(void)b;assert(irqs==0);switched++;}
static void *kmalloc(unsigned long n){return pcb_fail?NULL:test_alloc(n);}
static void kfree(void*p){test_free(p);}
static int setup_kstack(struct proc_struct*p){if(stack_fail)return -E_NO_MEM;p->kstack=(uintptr_t)test_alloc(KSTACKSIZE);return 0;}
static void put_kstack(struct proc_struct*p){test_free((void*)p->kstack);}
struct files_struct *files_create(void){if(files_fail)return NULL;struct files_struct*f=test_alloc(sizeof(*f));memset(f,0,sizeof(*f));return f;}
void files_destroy(struct files_struct*f){assert(f->files_count==0);test_free(f);}
int dup_files(struct files_struct*a,struct files_struct*b){a->pwd=b->pwd;return dup_fail?-E_NO_MEM:0;}
static struct mm_struct *mm_create(void){if(mm_fail)return NULL;struct mm_struct*m=test_alloc(sizeof(*m));m->refs=0;m->pgdir=NULL;return m;}
static int setup_pgdir(struct mm_struct*m){if(pgdir_fail)return -E_NO_MEM;m->pgdir=test_alloc(4096);return 0;}
static void put_pgdir(struct mm_struct*m){test_free(m->pgdir);}
static void mm_destroy(struct mm_struct*m){test_free(m);}
static void exit_mmap(struct mm_struct*m){(void)m;}
static int dup_mmap(struct mm_struct*a,struct mm_struct*b){(void)a;(void)b;return map_fail?-E_NO_MEM:0;}
static void lock_mm(struct mm_struct*m){(void)m;}
static void unlock_mm(struct mm_struct*m){(void)m;}
static void mm_count_inc(struct mm_struct*m){m->refs++;}
static void forkret(void){}
static int get_pid(void){static int p=100;return ++p;}
static void hash_proc(struct proc_struct*p){last=p;}
void wakeup_proc(struct proc_struct*p){p->state=PROC_RUNNABLE;}
#include "build/functions.h"
static void clean_child(struct proc_struct*p){put_files(p);put_kstack(p);if(p->mm&&--p->mm->refs==0){put_pgdir(p->mm);mm_destroy(p->mm);}current->cptr=NULL;list_del_init(&p->list_link);nr_process--;kfree(p);}
int main(void){
 list_init(&proc_list);struct proc_struct parent={0};parent.pid=1;current=&parent;parent.filesp=files_create();files_count_inc(parent.filesp);
 struct proc_struct*p=alloc_proc();check(p&&p->filesp==NULL&&p->pid==-1&&p->state==PROC_UNINIT,"PCB initializes filesp and state");check(list_empty(&p->run_link)&&p->lab6_priority==1,"scheduler fields initialized");kfree(p);
 struct trapframe tf={0};tf.status=SSTATUS_SPP;
 int pid=do_fork(CLONE_FS,0,&tf);p=last;
 check(pid>0&&p->filesp==parent.filesp&&files_count(parent.filesp)==2,"CLONE_FS shares table and increments reference");
 check(p->parent==&parent&&parent.cptr==p&&nr_process==1,"child registered once with parent");
 check(p->tf->gpr.a0==0&&p->tf->gpr.sp==(uintptr_t)p->tf,"kernel child return and stack");clean_child(p);
 check(files_count(parent.filesp)==1,"child cleanup preserves parent file table");
 pid=do_fork(0,0,&tf);p=last;check(pid>0&&p->filesp!=parent.filesp&&files_count(p->filesp)==1,"ordinary fork obtains separate file table");clean_child(p);
 pcb_fail=1;check(do_fork(0,0,&tf)==-E_NO_MEM,"PCB OOM");pcb_fail=0;
 stack_fail=1;check(do_fork(0,0,&tf)==-E_NO_MEM,"stack OOM rollback");stack_fail=0;
 files_fail=1;check(do_fork(0,0,&tf)==-E_NO_MEM,"file-table OOM rollback");files_fail=0;
 dup_fail=1;check(do_fork(0,0,&tf)==-E_NO_MEM,"dup_files failure rollback");dup_fail=0;
 parent.mm=mm_create();setup_pgdir(parent.mm);parent.mm->refs=1;
 mm_fail=1;check(do_fork(0,0,&tf)==-E_NO_MEM&&files_count(parent.filesp)==1,"mm failure releases child files");mm_fail=0;
 pgdir_fail=1;check(do_fork(0,0,&tf)==-E_NO_MEM&&files_count(parent.filesp)==1,"page-table allocation failure rollback");pgdir_fail=0;
 map_fail=1;check(do_fork(0,0,&tf)==-E_NO_MEM&&parent.mm->refs==1,"partial mm failure rollback");map_fail=0;
 pid=do_fork(CLONE_VM|CLONE_FS,0,&tf);p=last;check(pid>0&&p->mm==parent.mm&&parent.mm->refs==2,"CLONE_VM and CLONE_FS independently share resources");clean_child(p);
 tf.status=0;tf.gpr.sp=0x7fff0000;tf.epc=0x800020;
 pid=do_fork(0,tf.gpr.sp,&tf);p=last;check(pid>0&&p->mm!=parent.mm&&p->tf->gpr.sp==tf.gpr.sp&&p->tf->epc==tf.epc,"independent mm preserves user entry and stack");
 proc_run(p);check(current==p&&loaded_pgdir==p->pgdir&&flushed==1&&switched==1&&irqs==1,"switch installs page table flushes TLB and restores IRQ state");proc_run(p);check(switched==1,"same-process switch is skipped");
 irqs=0;proc_run(&parent);check(irqs==0&&switched==2,"already disabled interrupts remain disabled");irqs=1;clean_child(p);
 nr_process=MAX_PROCESS;check(do_fork(0,0,&tf)==-E_NO_FREE_PROC,"process limit checked before allocation");nr_process=0;
 put_pgdir(parent.mm);mm_destroy(parent.mm);files_count_dec(parent.filesp);files_destroy(parent.filesp);
 return finish();
}
