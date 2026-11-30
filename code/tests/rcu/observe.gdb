set pagination off
set confirm off
target remote 127.0.0.1:12487
break rcu_synchronize if d->readers[0]+d->readers[1]>0
continue
printf "RCU GP: existing readers before epoch flip\n"
p domain.readers
p domain.epoch
tbreak rcu_read_unlock
continue
printf "RCU old reader about to exit\n"
p r->slot
finish
printf "RCU after old reader exit; newer reader still active\n"
p domain.readers
break release_object
continue
printf "RCU reclamation callback with only new-generation reader active\n"
p domain.readers
p freed
detach
quit
