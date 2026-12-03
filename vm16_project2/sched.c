#include <stdio.h>
#include <string.h>
#include "vm16.h"
#include "hw.h"
#include "proc.h"
#include "sched.h"

#define MAX_HISTORY 256

/* What stats reports about a finished process, kept after its PCB is freed */
struct completion_record {
    int pid;
    int exit_status;
    char name[32];
    long arrival, first_run, completion, cpu_time, waiting;
};

/* A thread is queued at most once, so MAX_THREADS slots are always enough */
static int ready_queue[MAX_THREADS];
static int queue_len = 0;

static struct completion_record history[MAX_HISTORY];
static int history_len = 0;

static int current_policy = SCHED_RR;
static int time_quantum = 5;

static int switch_proc_cost = 2;
static int switch_thread_cost = 1;

static int running_tid = -1;

static long proc_switch_count = 0;
static long thread_switch_count = 0;

/* The thread that last held the CPU, even if it has since exited or blocked */
static int last_tid = -1;
static int last_pid = -1;

/* User instructions already charged to a thread */
static long cpu_charged = 0;

/* Purpose: Reset the scheduler to Round Robin with default settings
Signature:void -> void */
void sched_init(void)
{
    queue_len = 0;
    history_len = 0;
    last_tid = -1;
    last_pid = -1;
    cpu_charged = 0;
    current_policy = SCHED_RR;
    time_quantum = 5;
    switch_proc_cost = 2;
    switch_thread_cost = 1;
    running_tid = -1;
    proc_switch_count = 0;
    thread_switch_count = 0;
}

/* Purpose: Select the scheduling policy and quantum
Signature:int int -> void */
void sched_set_policy(int policy, int quantum)
{
    current_policy = policy;
    if (quantum > 0)
        time_quantum = quantum;
}

/* Purpose: Return the scheduling policy
Signature:void -> int */
int sched_get_policy(void) { return current_policy; }

/* Purpose: Return the Round Robin quantum
Signature:void -> int */
int sched_get_quantum(void) { return time_quantum; }

/* Purpose: Set the cost of a switch between processes
Signature:int -> void */
void sched_set_switch_proc_cost(int c) { switch_proc_cost = c; }

/* Purpose: Set the cost of a switch between threads of one process
Signature:int -> void */
void sched_set_switch_thread_cost(int c) { switch_thread_cost = c; }

/* Purpose: Return the cost of a switch between processes
Signature:void -> int */
int sched_get_switch_proc_cost(void) { return switch_proc_cost; }

/* Purpose: Return the cost of a switch between threads of one process
Signature:void -> int */
int sched_get_switch_thread_cost(void) { return switch_thread_cost; }

/* Purpose: Return the running thread ID, or -1
Signature:void -> int */
int sched_get_running_tid(void) { return running_tid; }

/* Purpose: Set the running thread ID
Signature:int -> void */
void sched_set_running_tid(int tid) { running_tid = tid; }

/* Purpose: Return 1 if a thread is in the ready queue
Signature:int -> int */
int sched_is_queued(int tid)
{
    for (int i = 0; i < queue_len; i++) {
        if (ready_queue[i] == tid)
            return 1;
    }
    return 0;
}

/* Purpose: Add a thread to the back of the ready queue
Signature:int -> void */
void sched_enqueue(int tid)
{
    struct tcb *t = thread_get(tid);
    if (!t || t->state == THREAD_EXIT)
        return;

    if (sched_is_queued(tid))
        return;

    ready_queue[queue_len++] = tid;
    t->state = THREAD_READY;
    proc_update_state(t->pid);
}

/* Purpose: Remove one entry from the ready queue
Signature:int -> void */
static void remove_at(int index)
{
    memmove(&ready_queue[index], &ready_queue[index + 1],
            (size_t)(queue_len - index - 1) * sizeof(ready_queue[0]));
    queue_len--;
}

/* Purpose: Remove a thread from the ready queue
Signature:int -> void */
void sched_remove(int tid)
{
    for (int i = 0; i < queue_len; i++) {
        if (ready_queue[i] == tid) {
            remove_at(i);
            return;
        }
    }
}

/* Purpose: Take the next Ready thread from the queue, or return -1
Signature:void -> int */
int sched_dequeue(void)
{
    while (queue_len > 0) {
        int tid = ready_queue[0];
        remove_at(0);
        struct tcb *t = thread_get(tid);
        if (t && t->state == THREAD_READY)
            return tid;
    }
    return -1;
}

/* Purpose: Charge instructions run since the last call to the running thread
Signature:void -> void */
void sched_account_cpu(void)
{
    long now = hw_get_user_instructions();
    long used = now - cpu_charged;
    struct tcb *t = thread_get(running_tid);

    cpu_charged = now;
    if (t && used > 0) {
        struct pcb *p = proc_get(t->pid);
        t->cpu_time += used;
        if (p)
            p->cpu_time += used;
    }
}

/* Purpose: Save the current thread, select the next one, and restore its context
Signature:struct cpu_context* const char* -> void */
void sched_dispatch(struct cpu_context *frame, const char *preempt_reason)
{
    struct tcb *curr_t = thread_get(running_tid);

    /* Save context of previously running thread if still active */
    if (curr_t && curr_t->state == THREAD_RUNNING) {
        curr_t->saved_PC = frame->PC;
        curr_t->saved_AC = frame->AC;
        curr_t->state = THREAD_READY;
        proc_update_state(curr_t->pid);
        sched_enqueue(curr_t->tid);
        proc_log_transition(curr_t->pid, curr_t->tid, THREAD_RUNNING, THREAD_READY, preempt_reason);
    }

    int next_tid = sched_dequeue();

    if (next_tid == -1) {
        /* No thread ready: idle */
        running_tid = -1;
        hw_set_idle(1);
        hw_timer_set(1);
        hw_set_relocation(0, OS_LIMIT);
        hw_set_trace_tag(0, 0);
        frame->MODE = KERNEL_MODE;
        frame->IE = 1;
        return;
    }

    struct tcb *next_t = thread_get(next_tid);
    struct pcb *next_p = proc_get(next_t->pid);
    char reason[40];

    reason[0] = '\0';
    hw_set_idle(0);

    /* Every change of thread is a context switch, including after EXIT or a block */
    if (last_tid != -1 && last_tid != next_tid) {
        int cost;
        if (last_pid == next_p->pid) {
            thread_switch_count++;
            cost = switch_thread_cost;
        } else {
            proc_switch_count++;
            cost = switch_proc_cost;
        }
        if (cost > 0) {
            hw_overhead(cost);
            snprintf(reason, sizeof(reason), "%d cycles switch overhead", cost);
        }
    }

    last_tid = next_tid;
    last_pid = next_p->pid;
    running_tid = next_tid;
    next_t->state = THREAD_RUNNING;
    proc_update_state(next_p->pid);

    if (next_p->first_run_time == -1)
        next_p->first_run_time = hw_clock();

    /* Restore context */
    frame->PC = next_t->saved_PC;
    frame->AC = next_t->saved_AC;
    frame->MODE = USER_MODE;
    frame->IE = 1;

    hw_set_relocation(next_p->base, next_p->limit);
    hw_set_trace_tag(next_p->pid, next_t->tid);

    if (current_policy == SCHED_RR)
        hw_timer_set(time_quantum);
    else
        hw_timer_set(20);

    proc_log_transition(next_p->pid, next_t->tid, THREAD_READY, THREAD_RUNNING, reason);
}

/* Purpose: Verify the running thread count and the ready queue contents
Signature:void -> void */
void sched_check_invariants(void)
{
    /* 1. At most one thread is RUNNING */
    int running_count = 0;
    for (int slot = 0; slot < MAX_THREADS; slot++) {
        struct tcb *t = thread_at_slot(slot);
        if (t && t->state == THREAD_RUNNING)
            running_count++;
    }
    if (running_count > 1) {
        printf("[os panic] invariant violation: %d threads marked RUNNING\n", running_count);
    }

    /* 2. Every READY thread is in ready queue exactly once */
    for (int slot = 0; slot < MAX_THREADS; slot++) {
        struct tcb *t = thread_at_slot(slot);
        if (t && t->state == THREAD_READY) {
            int count = 0;
            for (int i = 0; i < queue_len; i++) {
                if (ready_queue[i] == t->tid)
                    count++;
            }
            if (count != 1) {
                printf("[os warning] invariant: T%d is READY but in queue %d times\n", t->tid, count);
            }
        }
    }

    /* 3. No exited thread is in any queue */
    for (int i = 0; i < queue_len; i++) {
        struct tcb *t = thread_get(ready_queue[i]);
        if (t && t->state == THREAD_EXIT) {
            printf("[os panic] invariant violation: exited thread T%d found in ready queue\n", t->tid);
        }
    }
}

/* Purpose: Save a finished process's numbers, in PID order, for stats
Signature:const struct pcb* -> void */
void sched_record_completion(const struct pcb *p)
{
    if (history_len >= MAX_HISTORY)
        return;

    int i = history_len++;
    while (i > 0 && history[i - 1].pid > p->pid) {
        history[i] = history[i - 1];
        i--;
    }
    history[i].pid = p->pid;
    history[i].exit_status = p->exit_status;
    strcpy(history[i].name, p->name);
    history[i].arrival = p->arrival_time;
    history[i].first_run = p->first_run_time;
    history[i].completion = p->completion_time;
    history[i].cpu_time = p->cpu_time;
    history[i].waiting = p->waiting_time;
}

/* Purpose: Print the scheduling statistics
Signature:void -> void */
void sched_print_stats(void)
{
    printf("\n=== Scheduling Statistics ===\n");
    printf("Policy: %s", (current_policy == SCHED_RR) ? "Round Robin" : "FCFS");
    if (current_policy == SCHED_RR)
        printf(" (quantum = %d instructions)", time_quantum);
    printf("\n");

    long total_cycles = hw_clock();
    long user_inst = hw_get_user_instructions();
    long idle_cyc = hw_get_idle_cycles();
    long overhead_cyc = hw_get_overhead_cycles();

    printf("Total simulated cycles: %ld\n", total_cycles);
    printf("User instructions:      %ld (%.1f%%)\n", user_inst,
           total_cycles > 0 ? (100.0 * user_inst / total_cycles) : 0.0);
    printf("Kernel overhead cycles: %ld (%.1f%%)\n", overhead_cyc,
           total_cycles > 0 ? (100.0 * overhead_cyc / total_cycles) : 0.0);
    printf("Idle cycles:            %ld (%.1f%%)\n", idle_cyc,
           total_cycles > 0 ? (100.0 * idle_cyc / total_cycles) : 0.0);
    printf("Process switches:       %ld\n", proc_switch_count);
    printf("Thread switches:        %ld\n", thread_switch_count);

    int completed = history_len;
    double total_turnaround = 0;
    double total_waiting = 0;
    double total_response = 0;

    sched_account_cpu();

    printf("\n%-5s %-16s %-6s %-8s %-8s %-8s %-6s %-8s %-11s %-8s\n",
           "PID", "NAME", "EXIT", "ARRIVAL", "START", "FINISH", "CPU",
           "WAITING", "TURNAROUND", "RESPONSE");

    for (int i = 0; i < history_len; i++) {
        const struct completion_record *r = &history[i];
        long turnaround = r->completion - r->arrival;
        long response = (r->first_run >= 0) ? (r->first_run - r->arrival) : -1;

        total_turnaround += turnaround;
        total_waiting += r->waiting;
        if (response >= 0)
            total_response += response;

        printf("%-5d %-16s %-6d %-8ld %-8ld %-8ld %-6ld %-8ld %-11ld %-8ld\n",
               r->pid, r->name, r->exit_status, r->arrival, r->first_run,
               r->completion, r->cpu_time, r->waiting, turnaround, response);
    }

    /* Processes still in the system; zombies are already listed above */
    for (int slot = 0; slot < MAX_PROCS; slot++) {
        struct pcb *p = proc_at_slot(slot);
        if (p && p->state != STATE_EXIT) {
            long waiting = p->waiting_time;
            if (p->state == STATE_READY)
                waiting += total_cycles - p->ready_since;
            printf("%-5d %-16s %-6s %-8ld %-8ld %-8s %-6ld %-8ld %-11s %-8s\n",
                   p->pid, p->name, "-", p->arrival_time, p->first_run_time,
                   "-", p->cpu_time, waiting, "-", "-");
        }
    }

    if (completed > 0) {
        printf("\nAverage Turnaround Time: %.2f cycles\n", total_turnaround / completed);
        printf("Average Waiting Time:    %.2f cycles\n", total_waiting / completed);
        printf("Average Response Time:   %.2f cycles\n", total_response / completed);
    }
    double throughput = (total_cycles > 0) ? (completed * 100.0 / total_cycles) : 0.0;
    printf("Throughput:              %.2f processes / 100 cycles\n\n", throughput);
}

/* Purpose: Dispatch a thread if none is running
Signature:void -> void */
void sched_kickoff(void)
{
    if (running_tid == -1) {
        struct cpu_context frame;
        hw_get_current_context(&frame);
        sched_dispatch(&frame, NULL);
        hw_load_context(&frame);
    }
}

