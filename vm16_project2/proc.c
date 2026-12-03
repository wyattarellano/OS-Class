#include <stdio.h>
#include <string.h>
#include "vm16.h"
#include "hw.h"
#include "proc.h"
#include "sched.h"
#include "os.h"

static struct pcb proc_table[MAX_PROCS];
static struct tcb thread_table[MAX_THREADS];
static int partition_owner[NUM_PARTITIONS + 1]; /* 1 to 15, 0 is OS */

static int next_pid = 1;
static int next_tid = 1;
static int log_transitions = 1;

static const char *state_names[] = {
    "NEW", "READY", "RUNNING", "BLOCKED", "EXIT"
};

/* Purpose: Clear the process, thread and partition tables
Signature:void -> void */
void proc_init(void)
{
    memset(proc_table, 0, sizeof(proc_table));
    memset(thread_table, 0, sizeof(thread_table));
    memset(partition_owner, 0, sizeof(partition_owner));
    next_pid = 1;
    next_tid = 1;
    log_transitions = 1;
}

/* Purpose: Turn the state-transition log on or off
Signature:int -> void */
void proc_set_log(int on)
{
    log_transitions = on;
}

/* Purpose: Return 1 if the state-transition log is on
Signature:void -> int */
int proc_get_log(void)
{
    return log_transitions;
}

/* Purpose: Find a PCB by process ID, or return NULL
Signature:int -> struct pcb* */
struct pcb *proc_get(int pid)
{
    for (int i = 0; i < MAX_PROCS; i++) {
        if (proc_table[i].is_used && proc_table[i].pid == pid)
            return &proc_table[i];
    }
    return NULL;
}

/* Purpose: Find a TCB by thread ID, or return NULL
Signature:int -> struct tcb* */
struct tcb *thread_get(int tid)
{
    for (int i = 0; i < MAX_THREADS; i++) {
        if (thread_table[i].is_used && thread_table[i].tid == tid)
            return &thread_table[i];
    }
    return NULL;
}

/* Purpose: Return the PCB in a process table slot, or NULL if it is unused
Signature:int -> struct pcb* */
struct pcb *proc_at_slot(int slot)
{
    if (slot >= 0 && slot < MAX_PROCS && proc_table[slot].is_used)
        return &proc_table[slot];
    return NULL;
}

/* Purpose: Return the TCB in a thread table slot, or NULL if it is unused
Signature:int -> struct tcb* */
struct tcb *thread_at_slot(int slot)
{
    if (slot >= 0 && slot < MAX_THREADS && thread_table[slot].is_used)
        return &thread_table[slot];
    return NULL;
}

/* Purpose: Set an "at <t> run" process's arrival to t, even if a switch delayed its creation
Signature:int long -> void */
void proc_set_arrival(int pid, long arrival)
{
    struct pcb *p = proc_get(pid);
    if (p) {
        p->arrival_time = arrival;
        p->ready_since = arrival;
    }
}

/* Purpose: Find a free memory partition, or return -1
Signature:void -> int */
int proc_allocate_partition(void)
{
    for (int p = 1; p <= NUM_PARTITIONS; p++) {
        if (partition_owner[p] == 0)
            return p;
    }
    return -1;
}

/* Purpose: Mark a memory partition as free
Signature:int -> void */
void proc_free_partition(int part)
{
    if (part >= 1 && part <= NUM_PARTITIONS)
        partition_owner[part] = 0;
}

/* Purpose: Print one thread state change
Signature:int int int int const char* -> void */
void proc_log_transition(int pid, int tid, int old_state, int new_state, const char *reason)
{
    if (!log_transitions)
        return;
    printf("[t=%ld] P%d.T%d %s -> %s", hw_clock(), pid, tid,
           state_names[old_state], state_names[new_state]);
    if (reason && reason[0])
        printf("      (%s)", reason);
    printf("\n");
}

/* Purpose: Set a process state from its thread states and track its waiting time
Signature:int -> void */
void proc_update_state(int pid)
{
    struct pcb *p = proc_get(pid);
    if (!p)
        return;

    int has_running = 0;
    int has_ready = 0;
    int has_blocked = 0;
    int active_threads = 0;
    int new_state = p->state;

    for (int i = 0; i < p->num_threads; i++) {
        struct tcb *t = thread_get(p->thread_ids[i]);
        if (!t)
            continue;
        if (t->state != THREAD_EXIT)
            active_threads++;
        if (t->state == THREAD_RUNNING)
            has_running = 1;
        else if (t->state == THREAD_READY)
            has_ready = 1;
        else if (t->state == THREAD_BLOCKED)
            has_blocked = 1;
    }

    if (active_threads == 0 && p->state != STATE_NEW) {
        new_state = STATE_EXIT;
    } else if (has_running) {
        new_state = STATE_RUNNING;
    } else if (has_ready) {
        new_state = STATE_READY;
    } else if (has_blocked) {
        new_state = STATE_BLOCKED;
    }

    /* Waiting time is the time the process spends in the Ready state */
    if (new_state != p->state) {
        if (p->state == STATE_READY)
            p->waiting_time += hw_clock() - p->ready_since;
        if (new_state == STATE_READY)
            p->ready_since = hw_clock();
        p->state = new_state;
    }
}

/* Purpose: Create a Ready thread in a process and return its ID, or -1
Signature:int int -> int */
int thread_create(int pid, int start_pc)
{
    struct pcb *p = proc_get(pid);
    if (!p || p->num_threads >= MAX_THREADS_PER_PROC)
        return -1;

    int slot = -1;
    for (int i = 0; i < MAX_THREADS; i++) {
        if (!thread_table[i].is_used) {
            slot = i;
            break;
        }
    }
    if (slot == -1)
        return -1;

    struct tcb *t = &thread_table[slot];
    memset(t, 0, sizeof(*t));
    t->tid = next_tid++;
    t->pid = pid;
    t->state = THREAD_READY;
    t->saved_PC = start_pc;
    t->saved_AC = t->tid; /* Task G2: new thread starts with AC = its own TID */
    t->wait_event = WAIT_NONE;
    t->wait_param = 0;
    t->cpu_time = 0;
    t->is_used = 1;

    p->thread_ids[p->num_threads++] = t->tid;
    proc_update_state(pid);

    proc_log_transition(pid, t->tid, THREAD_NEW, THREAD_READY, "thread created");
    return t->tid;
}

/* Purpose: Create a process, load its program, and return its ID, or -1
Signature:const char* const int[] int int -> int */
int proc_create(const char *name, const int code[], int len, int parent_pid)
{
    int slot = -1;
    for (int i = 0; i < MAX_PROCS; i++) {
        if (!proc_table[i].is_used) {
            slot = i;
            break;
        }
    }
    if (slot == -1) {
        printf("[os] error: process table full\n");
        return -1;
    }

    int part = proc_allocate_partition();
    if (part == -1) {
        printf("[os] error: no free memory partition\n");
        return -1;
    }

    struct pcb *p = &proc_table[slot];
    memset(p, 0, sizeof(*p));
    p->pid = next_pid++;
    p->parent_pid = parent_pid;
    p->state = STATE_NEW;
    p->partition = part;
    p->base = part * PARTITION_SIZE;
    p->limit = PARTITION_SIZE;
    p->exit_status = 0;
    p->arrival_time = hw_clock();
    p->first_run_time = -1;
    p->completion_time = -1;
    p->cpu_time = 0;
    p->waiting_time = 0;
    p->is_used = 1;
    strncpy(p->name, name ? name : "proc", sizeof(p->name) - 1);

    partition_owner[part] = p->pid;

    /* Copy program into partition */
    for (int i = 0; i < PARTITION_SIZE; i++) {
        int word = (i < len) ? code[i] : 0;
        hw_mem_write_physical(p->base + i, word);
    }

    /* Create main thread */
    int tid = thread_create(p->pid, 0);
    if (tid == -1) {
        proc_free_partition(part);
        p->is_used = 0;
        return -1;
    }

    /* Main thread initial AC is 0 */
    struct tcb *main_t = thread_get(tid);
    if (main_t)
        main_t->saved_AC = 0;

    p->state = STATE_READY;
    printf("[os] P%d created (%s), partition %d, BASE=0x%03X, main thread T%d\n",
           p->pid, p->name, p->partition, p->base, tid);
    return p->pid;
}

/* Purpose: Copy a process and its calling thread and return the child ID, or -1
Signature:int int -> int */
int proc_fork(int parent_pid, int calling_tid)
{
    struct pcb *parent = proc_get(parent_pid);
    struct tcb *caller = thread_get(calling_tid);
    if (!parent || !caller)
        return -1;

    int slot = -1;
    for (int i = 0; i < MAX_PROCS; i++) {
        if (!proc_table[i].is_used) {
            slot = i;
            break;
        }
    }
    if (slot == -1)
        return -1;

    int part = proc_allocate_partition();
    if (part == -1)
        return -1;

    struct pcb *child = &proc_table[slot];
    memset(child, 0, sizeof(*child));
    child->pid = next_pid++;
    child->parent_pid = parent_pid;
    child->state = STATE_READY;
    child->partition = part;
    child->base = part * PARTITION_SIZE;
    child->limit = PARTITION_SIZE;
    child->exit_status = 0;
    child->arrival_time = hw_clock();
    child->ready_since = hw_clock();
    child->first_run_time = -1;
    child->completion_time = -1;
    child->is_used = 1;
    snprintf(child->name, sizeof(child->name), "%.20s_child", parent->name);

    partition_owner[part] = child->pid;

    /* Copy entire 256-word partition from parent to child */
    for (int i = 0; i < PARTITION_SIZE; i++) {
        int word = hw_mem_read_physical(parent->base + i);
        hw_mem_write_physical(child->base + i, word);
    }

    /* Create one thread that is a copy of calling thread */
    int tslot = -1;
    for (int i = 0; i < MAX_THREADS; i++) {
        if (!thread_table[i].is_used) {
            tslot = i;
            break;
        }
    }
    if (tslot == -1) {
        proc_free_partition(part);
        child->is_used = 0;
        return -1;
    }

    struct tcb *ct = &thread_table[tslot];
    memset(ct, 0, sizeof(*ct));
    ct->tid = next_tid++;
    ct->pid = child->pid;
    ct->state = THREAD_READY;
    ct->saved_PC = caller->saved_PC;
    ct->saved_AC = 0; /* Child returns 0 from fork */
    ct->wait_event = WAIT_NONE;
    ct->is_used = 1;

    child->thread_ids[child->num_threads++] = ct->tid;

    proc_log_transition(child->pid, ct->tid, THREAD_NEW, THREAD_READY, "forked from parent");
    return child->pid;
}

/* Purpose: End one thread, wake its joiners, and end the process if it was the last
Signature:int const char* -> void */
void thread_exit(int tid, const char *reason)
{
    struct tcb *t = thread_get(tid);
    if (!t)
        return;

    int old_state = t->state;
    t->state = THREAD_EXIT;
    proc_log_transition(t->pid, t->tid, old_state, THREAD_EXIT, reason ? reason : "thread exit");

    struct pcb *p = proc_get(t->pid);
    if (!p)
        return;

    /* Check if any threads are waiting to join this thread */
    for (int i = 0; i < MAX_THREADS; i++) {
        if (thread_table[i].is_used &&
            thread_table[i].pid == t->pid &&
            thread_table[i].state == THREAD_BLOCKED &&
            thread_table[i].wait_event == WAIT_THREAD &&
            thread_table[i].wait_param == tid) {
            thread_table[i].state = THREAD_READY;
            thread_table[i].wait_event = WAIT_NONE;
            thread_table[i].saved_AC = 0; /* Join success returns 0 */
            sched_enqueue(thread_table[i].tid);
            proc_log_transition(thread_table[i].pid, thread_table[i].tid,
                                THREAD_BLOCKED, THREAD_READY, "joined thread exited");
        }
    }

    /* Check if all threads exited */
    int all_done = 1;
    for (int i = 0; i < p->num_threads; i++) {
        struct tcb *other = thread_get(p->thread_ids[i]);
        if (other && other->state != THREAD_EXIT) {
            all_done = 0;
            break;
        }
    }

    if (all_done) {
        proc_exit(p->pid, 0, "last thread exited");
    } else {
        proc_update_state(p->pid);
    }
}

/* Purpose: End a process, free its partition, wake its parent, and handle its children
Signature:int int const char* -> void */
void proc_exit(int pid, int exit_status, const char *reason)
{
    struct pcb *p = proc_get(pid);
    if (!p || p->state == STATE_EXIT)
        return;

    p->state = STATE_EXIT;
    p->exit_status = exit_status;
    p->completion_time = hw_clock();
    sched_record_completion(p);

    /* Terminate all threads belonging to this process */
    for (int i = 0; i < p->num_threads; i++) {
        struct tcb *t = thread_get(p->thread_ids[i]);
        if (t && t->state != THREAD_EXIT) {
            int old_state = t->state;
            t->state = THREAD_EXIT;
            sched_remove(t->tid);
            os_io_cancel(t->tid);
            proc_log_transition(p->pid, t->tid, old_state, THREAD_EXIT, reason);
        }
    }

    /* Free partition memory */
    if (p->partition > 0) {
        proc_free_partition(p->partition);
        p->partition = 0;
    }

    /* Wake up parent if waiting for child */
    int collected = 0;
    struct pcb *parent = proc_get(p->parent_pid);
    if (parent) {
        for (int i = 0; i < parent->num_threads; i++) {
            struct tcb *pt = thread_get(parent->thread_ids[i]);
            if (pt && pt->state == THREAD_BLOCKED && pt->wait_event == WAIT_CHILD) {
                if (pt->wait_param == 0 || pt->wait_param == pid) {
                    pt->state = THREAD_READY;
                    pt->wait_event = WAIT_NONE;
                    pt->saved_AC = exit_status;
                    sched_enqueue(pt->tid);
                    proc_log_transition(parent->pid, pt->tid, THREAD_BLOCKED, THREAD_READY, "child exited");
                    collected = 1;
                    break;
                }
            }
        }
    }

    /* Orphans get parent 0. A zombie child has nobody left to collect it. */
    for (int i = 0; i < MAX_PROCS; i++) {
        if (proc_table[i].is_used && proc_table[i].parent_pid == pid) {
            if (proc_table[i].state == STATE_EXIT)
                proc_release(&proc_table[i]);
            else
                proc_table[i].parent_pid = 0;
        }
    }

    /* Keep the PCB as a zombie only while a live parent may still WAIT for it */
    if (collected || p->parent_pid == 0)
        proc_release(p);
}

/* Purpose: Return an exited process's PCB and TCBs to the tables
Signature:struct pcb* -> void */
void proc_release(struct pcb *p)
{
    for (int i = 0; i < p->num_threads; i++) {
        struct tcb *t = thread_get(p->thread_ids[i]);
        if (t)
            t->is_used = 0;
    }
    p->is_used = 0;
}

/* Purpose: Count the processes that have not exited
Signature:void -> int */
int proc_count_active(void)
{
    int count = 0;
    for (int i = 0; i < MAX_PROCS; i++) {
        if (proc_table[i].is_used && proc_table[i].state != STATE_EXIT)
            count++;
    }
    return count;
}

/* Purpose: Print the process and thread tables
Signature:void -> void */
void proc_print_ps(void)
{
    printf("\n=== Process Table ===\n");
    printf("%-5s %-7s %-8s %-6s %-12s %-6s %-6s\n",
           "PID", "PPID", "STATE", "PART", "NAME", "EXIT", "CPU");
    for (int i = 0; i < MAX_PROCS; i++) {
        if (proc_table[i].is_used) {
            printf("%-5d %-7d %-8s %-6d %-12s %-6d %-6ld\n",
                   proc_table[i].pid,
                   proc_table[i].parent_pid,
                   state_names[proc_table[i].state],
                   proc_table[i].partition,
                   proc_table[i].name,
                   proc_table[i].exit_status,
                   proc_table[i].cpu_time);
        }
    }

    printf("\n=== Thread Table ===\n");
    printf("%-5s %-5s %-8s %-8s %-8s %-6s %-12s\n",
           "TID", "PID", "STATE", "PC", "AC", "CPU", "WAITING_FOR");
    for (int i = 0; i < MAX_THREADS; i++) {
        if (thread_table[i].is_used) {
            const char *wevent = "none";
            if (thread_table[i].wait_event == WAIT_IO) wevent = "I/O device";
            else if (thread_table[i].wait_event == WAIT_SLEEP) wevent = "sleep timer";
            else if (thread_table[i].wait_event == WAIT_CHILD) wevent = "child exit";
            else if (thread_table[i].wait_event == WAIT_THREAD) wevent = "thread exit";

            printf("%-5d %-5d %-8s 0x%03X    %-8d %-6ld %-12s\n",
                   thread_table[i].tid,
                   thread_table[i].pid,
                   state_names[thread_table[i].state],
                   thread_table[i].saved_PC,
                   thread_table[i].saved_AC,
                   thread_table[i].cpu_time,
                   wevent);
        }
    }
    printf("\n");
}

