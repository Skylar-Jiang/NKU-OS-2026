#include <stdio.h>
#include <stdlib.h>
static int total,failed,live;
void *test_alloc(unsigned long n){void*p=malloc(n);if(!p)abort();live++;return p;}
void test_free(void *p){if(p){live--;free(p);}}
void check(int ok,const char *n){total++;failed+=!ok;printf("%s %s\n",ok?"PASS":"FAIL",n);}
int finish(void){printf("SUMMARY checks=%d failed=%d live_allocations=%d\n",total,failed,live);return failed||live?1:0;}
void __attribute__((noreturn)) __panic(const char*f,int l,const char*fmt,...){fprintf(stderr,"PANIC %s:%d %s\n",f,l,fmt);abort();}
