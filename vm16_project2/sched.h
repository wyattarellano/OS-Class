#ifndef SCHED_H
#define SCHED_H

#include "vm16.h"

struct pcb;

void sched_init(void);
void sched_set_policy(int policy, int quantum);
int sched_get_policy(void);
int sched_get_quantum(void);

void sched_set_switch_proc_cost(int c);
void sched_set_switch_thread_cost(int c);
int sched_get_switch_proc_cost(void);
int sched_get_switch_thread_cost(void);

void sched_enqueue(int tid);
int sched_dequeue(void);
int sched_is_queued(int tid);
void sched_remove(int tid);

int sched_get_running_tid(void);
void sched_set_running_tid(int tid);

void sched_dispatch(struct cpu_context *frame, const char *preempt_reason);
void sched_check_invariants(void);

void sched_print_stats(void);
void sched_record_completion(const struct pcb *p);
void sched_account_cpu(void);
void sched_kickoff(void);

#endif /* SCHED_H */

