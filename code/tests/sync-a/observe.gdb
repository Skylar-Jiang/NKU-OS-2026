set pagination off
set confirm off
target remote 127.0.0.1:12478
break cond_wait
continue
printf "A WAIT ENTRY: pid, cv waiters, urgent signalers\n"
p current->pid
p cvp->count
p cvp->owner->next_count
disable 1
tbreak schedule
continue
printf "A WAITER BLOCKED: state and wait_state (WT_KSEM=256)\n"
p current->state
p current->wait_state
bt 5
break cond_signal if cvp->count > 0
continue
printf "A SIGNAL WITH WAITER: pid and cv waiters\n"
p current->pid
p cvp->count
disable 3
tbreak schedule
continue
printf "A SIGNALER BLOCKED: state, wait_state and call chain\n"
p current->state
p current->wait_state
bt 5
tbreak monitor.c:44
continue
printf "A WAITER RESUMED: pid, waiters and urgent queue count\n"
p current->pid
p cvp->count
p cvp->owner->next_count
p cvp->owner->mutex.value
bt 4
detach
quit
