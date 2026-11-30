#ifndef __KERN_FS_PIPE_DESIGN_H__
#define __KERN_FS_PIPE_DESIGN_H__

/* Lab8 Challenge 1: design declarations only, not a registered VFS driver. */
#include <defs.h>
#include <sem.h>
#include <wait.h>

#define PIPE_DESIGN_CAPACITY 4096
#define PIPE_DESIGN_ATOMIC_MAX 512

struct pipe_design {
    uint8_t data[PIPE_DESIGN_CAPACITY];
    size_t read_pos, write_pos, used;
    unsigned readers, writers;  // Live open endpoints, not processes.
    unsigned active_ops;        // Pins held by running/blocked operations.
    semaphore_t mutex;
    wait_queue_t readable, writable;
};

struct pipe_endpoint_design {
    struct pipe_design *pipe;
    unsigned references;        // dup/fork references to this open endpoint.
    bool readable;             // true = read endpoint, false = write endpoint.
};

/* Return 0 or a negative kernel error; read/write return count via done.
 * Kernel-buffer interfaces: a future syscall layer must validate user memory.
 * create installs both descriptors or rolls back all acquired resources.
 */
int pipe_design_create(int fds[2]);
int pipe_design_read(struct pipe_endpoint_design *, void *, size_t, size_t *done);
int pipe_design_write(struct pipe_endpoint_design *, const void *, size_t, size_t *done);
void pipe_design_get(struct pipe_endpoint_design *);
void pipe_design_close(struct pipe_endpoint_design *);

#endif
