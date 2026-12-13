# GDB observation of a tracked mutex. run_qemu.sh replaces the @...@ line
# numbers (taken from kern/sync/deadlock.c) and the port before use.
set pagination off
set confirm off
set print pretty off
target remote 127.0.0.1:@PORT@

define show_edges
  set $i = 0
  while $i < 64
    if waiters[$i].proc != 0
      printf "[GDB]     wait edge: pid %d -> lock '%s' (owner pid %d)\n", waiters[$i].pid, waiters[$i].lock->name, waiters[$i].lock->owner_pid
    end
    set $i = $i + 1
  end
end

# 1. a thread asks for a tracked mutex
break dl_mutex_lock
commands
  silent
  printf "[GDB] dl_mutex_lock  pid=%d '%s' wants '%s': owner pid=%d, sem.value=%d\n", current->pid, current->name, lock->name, lock->owner_pid, lock->sem.value
  continue
end

# 2. the mutex was free: ownership recorded right after try_down()
break deadlock.c:@ACQUIRED@
commands
  silent
  printf "[GDB] acquired       pid=%d owns '%s' (sem.value=%d)\n", current->pid, lock->name, lock->sem.value
  continue
end

# 3. held by another thread: the wait edge exists before blocking.
#    sem is the first member of dl_mutex_t, so this only matches tracked
#    mutexes, not the barrier semaphores of the test.
break down if ((dl_mutex_t *)sem)->magic == 0x4c4f434b
commands
  silent
  printf "[GDB] down()         pid=%d state=%d (2=RUNNABLE) blocks on '%s' owned by pid %d\n", current->pid, current->state, ((dl_mutex_t *)sem)->name, ((dl_mutex_t *)sem)->owner_pid
  show_edges
  continue
end

# 4. inside schedule(): the blocked thread is now SLEEPING with WT_KSEM
break schedule if current->state == 1 && current->wait_state == 0x100 && nr_waiters > 0
commands
  silent
  printf "[GDB] schedule()     pid=%d state=%d (1=SLEEPING) wait_state=0x%x\n", current->pid, current->state, current->wait_state
  continue
end

# 5. unlock hands the mutex over to the first queued waiter
break deadlock.c:@HANDOFF@
commands
  silent
  set $first = (wait_t *)((char *)lock->sem.wait_queue.wait_head.next - (long)&((wait_t *)0)->wait_link)
  printf "[GDB] hand-over      pid=%d releases '%s' to first waiter pid %d (state=%d)\n", current->pid, lock->name, $first->proc->pid, $first->proc->state
  continue
end

# 6. the woken thread returns from down(): edge removed, owner exact
break deadlock.c:@AFTER_DOWN@
commands
  silent
  printf "[GDB] woken up       pid=%d state=%d returns from down() on '%s' (owner pid %d)\n", current->pid, current->state, lock->name, lock->owner_pid
  continue
end

# 7. a cycle was found
break deadlock_handle_violation
commands
  silent
  printf "[GDB] violation      kind=%d chain_len=%d cycle: %d -> %d -> ... circular=%d\n", r->kind, r->chain_len, r->chain[0].pid, r->chain[1].pid, r->circular_wait
  show_edges
  bt 4
  continue
end

# 8. the real kernel monitor is entered with interrupts off
break kmonitor
commands
  silent
  printf "[GDB] kmonitor() entered by pid=%d '%s'\n", current->pid, current->name
  info registers sstatus
  bt 4
  kill
  quit
end

continue
