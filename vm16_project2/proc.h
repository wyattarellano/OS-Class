#ifndef PROC_H
#define PROC_H

#include "vm16.h"

struct tcb {
    int tid;
    int pid;
    int state;
    int saved_PC;
    int saved_AC;
    int wait_event;
    int wait_param;
    long cpu_time;
    int is_used;
};

struct pcb {
    int pid;
    int parent_pid;
    int state;
    int partition;
    int base;
    int limit;
    int exit_status;
    int thread_ids[MAX_THREADS_PER_PROC];
    int num_threads;
    long arrival_time;
    long first_run_time;
    long completion_time;
    long cpu_time;
    long waiting_time;
    long ready_since;
    char name[32];
    int is_used;
};

void proc_init(void);
struct pcb *proc_get(int pid);
struct tcb *thread_get(int tid);
struct pcb *proc_at_slot(int slot);
struct tcb *thread_at_slot(int slot);

int proc_allocate_partition(void);
void proc_free_partition(int part);

int proc_create(const char *name, const int code[], int len, int parent_pid);
int proc_fork(int parent_pid, int calling_tid);
void proc_exit(int pid, int exit_status, const char *reason);
void proc_release(struct pcb *p);
void proc_set_arrival(int pid, long arrival);

int thread_create(int pid, int start_pc);
void thread_exit(int tid, const char *reason);

void proc_update_state(int pid);
void proc_log_transition(int pid, int tid, int old_state, int new_state, const char *reason);
void proc_set_log(int on);
int proc_get_log(void);

int proc_count_active(void);
void proc_print_ps(void);

#endif /* PROC_H */

