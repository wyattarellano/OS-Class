#include <stdio.h>
#include <string.h>
#include "vm16.h"
#include "hw.h"
#include "proc.h"
#include "sched.h"
#include "os.h"

static int io_device_time = 15;

/* Threads waiting for the I/O device; entry 0 is the request being served */
static int io_queue[MAX_THREADS];
static int io_q_len = 0;

static long timer_count = 0;
static long syscall_count = 0;
static long fault_count = 0;

/* Purpose: Return the number of timer interrupts taken by running threads
Signature:void -> long */
long os_get_timer_count(void) { return timer_count; }

/* Purpose: Return the number of system calls made
Signature:void -> long */
long os_get_syscall_count(void) { return syscall_count; }

/* Purpose: Return the number of faults that ended a process
Signature:void -> long */
long os_get_fault_count(void) { return fault_count; }

/* Purpose: Remove one entry from the I/O queue
Signature:int -> void */
static void io_queue_remove_at(int index)
{
    memmove(&io_queue[index], &io_queue[index + 1],
            (size_t)(io_q_len - index - 1) * sizeof(io_queue[0]));
    io_q_len--;
}

/* Purpose: Remove an exited thread's I/O request, leaving an empty entry if it is being served
Signature:int -> void */
void os_io_cancel(int tid)
{
    for (int i = 0; i < io_q_len; i++) {
        if (io_queue[i] == tid) {
            if (i == 0)
                io_queue[0] = -1;
            else
                io_queue_remove_at(i);
            return;
        }
    }
}

/* Purpose: Write a system call result to the frame and the saved AC
Signature:struct cpu_context* struct tcb* int -> void */
static void sys_return(struct cpu_context *frame, struct tcb *t, int value)
{
    frame->AC = value;
    t->saved_AC = value;
}

/* Purpose: Check the scheduler queues and the I/O queue after an interrupt
Signature:void -> void */
static void check_invariants(void)
{
    sched_check_invariants();
    for (int i = 0; i < io_q_len; i++) {
        struct tcb *t = thread_get(io_queue[i]);
        if (t && t->state == THREAD_EXIT)
            printf("[os panic] invariant violation: exited thread T%d found in I/O queue\n", t->tid);
    }
}

/* Purpose: Reset the I/O queue, I/O time and OS counters
Signature:void -> void */
void os_init(void)
{
    io_device_time = 15;
    io_q_len = 0;
    timer_count = 0;
    syscall_count = 0;
    fault_count = 0;
}

/* Purpose: Set how many cycles an I/O operation takes
Signature:int -> void */
void os_set_io_cycles(int cycles)
{
    if (cycles > 0)
        io_device_time = cycles;
}

/* Purpose: Return how many cycles an I/O operation takes
Signature:void -> int */
int os_get_io_cycles(void)
{
    return io_device_time;
}

/* Purpose: Move sleeping threads whose time has passed to Ready
Signature:void -> void */
void os_check_sleeping_threads(void)
{
    long now = hw_clock();
    for (int slot = 0; slot < MAX_THREADS; slot++) {
        struct tcb *t = thread_at_slot(slot);
        if (t && t->state == THREAD_BLOCKED && t->wait_event == WAIT_SLEEP) {
            if (now >= t->wait_param) {
                t->state = THREAD_READY;
                t->wait_event = WAIT_NONE;
                t->saved_AC = 0;
                sched_enqueue(t->tid);
                proc_log_transition(t->pid, t->tid, THREAD_BLOCKED, THREAD_READY, "sleep timer expired");
            }
        }
    }
}

/* Purpose: Perform the system call requested by the running thread
Signature:struct cpu_context* -> void */
static void handle_syscall(struct cpu_context *frame)
{
    int running_tid = sched_get_running_tid();
    struct tcb *curr_t = thread_get(running_tid);
    if (!curr_t)
        return;
    struct pcb *curr_p = proc_get(curr_t->pid);
    if (!curr_p)
        return;

    int sys_num = hw_get_syscall_num();

    switch (sys_num) {
        case SYS_EXIT:
            proc_exit(curr_p->pid, frame->AC, "syscall exit");
            sched_set_running_tid(-1);
            sched_dispatch(frame, NULL);
            break;

        case SYS_PRINT:
            printf("%d ", frame->AC);
            break;

        case SYS_NEWLINE:
            printf("\n");
            break;

        case SYS_GETPID:
            sys_return(frame, curr_t, curr_p->pid);
            break;

        case SYS_FORK: {
            curr_t->saved_PC = frame->PC;
            curr_t->saved_AC = frame->AC;
            int child_pid = proc_fork(curr_p->pid, curr_t->tid);
            if (child_pid > 0) {
                struct pcb *child = proc_get(child_pid);
                if (child && child->num_threads > 0) {
                    sched_enqueue(child->thread_ids[0]);
                }
                sys_return(frame, curr_t, child_pid);
            } else {
                sys_return(frame, curr_t, -1);
            }
            break;
        }

        case SYS_WAIT: {
            int target_child = frame->AC;
            /* Look for a matching child, preferring one that has already exited */
            int found_child = 0;
            struct pcb *zombie = NULL;

            for (int i = 0; i < MAX_PROCS; i++) {
                struct pcb *p = proc_at_slot(i);
                if (!p || p->parent_pid != curr_p->pid)
                    continue;
                if (target_child != 0 && target_child != p->pid)
                    continue;
                found_child = 1;
                if (p->state == STATE_EXIT) {
                    zombie = p;
                    break;
                }
            }

            if (zombie) {
                /* Child already finished: collect its status and free its PCB */
                int status = zombie->exit_status;
                proc_release(zombie);
                sys_return(frame, curr_t, status);
            } else if (found_child) {
                /* Child still running: block until it exits */
                curr_t->state = THREAD_BLOCKED;
                curr_t->wait_event = WAIT_CHILD;
                curr_t->wait_param = target_child;
                curr_t->saved_PC = frame->PC;
                proc_update_state(curr_p->pid);
                proc_log_transition(curr_p->pid, curr_t->tid, THREAD_RUNNING, THREAD_BLOCKED, "waiting for child");
                sched_set_running_tid(-1);
                sched_dispatch(frame, NULL);
            } else {
                /* No matching child exists */
                sys_return(frame, curr_t, -1);
            }
            break;
        }

        case SYS_SLEEP: {
            int sleep_cycles = (frame->AC > 0) ? frame->AC : 0;
            curr_t->state = THREAD_BLOCKED;
            curr_t->wait_event = WAIT_SLEEP;
            curr_t->wait_param = hw_clock() + sleep_cycles;
            curr_t->saved_PC = frame->PC;
            curr_t->saved_AC = 0;
            proc_update_state(curr_p->pid);
            proc_log_transition(curr_p->pid, curr_t->tid, THREAD_RUNNING, THREAD_BLOCKED, "sleeping");
            sched_set_running_tid(-1);
            sched_dispatch(frame, NULL);
            break;
        }

        case SYS_YIELD:
            curr_t->saved_PC = frame->PC;
            curr_t->saved_AC = frame->AC;
            sched_dispatch(frame, "yield");
            break;

        case SYS_IO: {
            curr_t->state = THREAD_BLOCKED;
            curr_t->wait_event = WAIT_IO;
            curr_t->wait_param = 0;
            curr_t->saved_PC = frame->PC;
            curr_t->saved_AC = 0;
            proc_update_state(curr_p->pid);
            proc_log_transition(curr_p->pid, curr_t->tid, THREAD_RUNNING, THREAD_BLOCKED, "I/O request");

            /* A request that is first in line starts the device; others wait */
            io_queue[io_q_len++] = curr_t->tid;
            if (io_q_len == 1) {
                hw_io_start(io_device_time);
            }

            sched_set_running_tid(-1);
            sched_dispatch(frame, NULL);
            break;
        }

        case SYS_THREAD_CREATE: {
            int start_pc = frame->AC;
            int new_tid = -1;
            if (start_pc >= 0 && start_pc < curr_p->limit)
                new_tid = thread_create(curr_p->pid, start_pc);
            if (new_tid > 0)
                sched_enqueue(new_tid);
            sys_return(frame, curr_t, new_tid);
            break;
        }

        case SYS_THREAD_EXIT:
            thread_exit(curr_t->tid, "thread exit syscall");
            sched_set_running_tid(-1);
            sched_dispatch(frame, NULL);
            break;

        case SYS_THREAD_JOIN: {
            int target_tid = frame->AC;
            struct tcb *target = thread_get(target_tid);
            if (target && target->pid == curr_p->pid && target != curr_t) {
                if (target->state == THREAD_EXIT) {
                    sys_return(frame, curr_t, 0);
                } else {
                    curr_t->state = THREAD_BLOCKED;
                    curr_t->wait_event = WAIT_THREAD;
                    curr_t->wait_param = target_tid;
                    curr_t->saved_PC = frame->PC;
                    proc_update_state(curr_p->pid);
                    proc_log_transition(curr_p->pid, curr_t->tid, THREAD_RUNNING, THREAD_BLOCKED, "joining thread");
                    sched_set_running_tid(-1);
                    sched_dispatch(frame, NULL);
                }
            } else {
                sys_return(frame, curr_t, -1);
            }
            break;
        }

        case SYS_GETTID:
            sys_return(frame, curr_t, curr_t->tid);
            break;

        default:
            printf("[os] ILLEGAL: unknown system call %d by P%d.T%d\n", sys_num, curr_p->pid, curr_t->tid);
            fault_count++;
            proc_exit(curr_p->pid, -1, "invalid syscall");
            sched_set_running_tid(-1);
            sched_dispatch(frame, NULL);
            break;
    }
}

/* Purpose: Respond to an interrupt; the only entry from the hardware into the OS
Signature:int struct cpu_context* -> void */
void os_handle_interrupt(int type, struct cpu_context *frame)
{
    int running_tid = sched_get_running_tid();
    struct tcb *curr_t = thread_get(running_tid);

    /* 1. If a thread was running, save context into its TCB */
    sched_account_cpu();
    if (curr_t && curr_t->state == THREAD_RUNNING) {
        curr_t->saved_PC = frame->PC;
        curr_t->saved_AC = frame->AC;
    }

    /* 2. Handle interrupt by type */
    switch (type) {
        case INT_SYSCALL:
            syscall_count++;
            handle_syscall(frame);
            break;

        case INT_TIMER:
            os_check_sleeping_threads();
            if (curr_t && curr_t->state == THREAD_RUNNING) {
                timer_count++;
                if (sched_get_policy() == SCHED_RR) {
                    sched_dispatch(frame, "quantum expired");
                } else {
                    /* Under FCFS, reload timer for bookkeeping without preempting */
                    hw_timer_set(20);
                }
            } else if (hw_is_idle()) {
                sched_dispatch(frame, NULL);
            }
            break;

        case INT_IO: {
            if (io_q_len > 0) {
                int finished_tid = io_queue[0];
                io_queue_remove_at(0);
                struct tcb *t = thread_get(finished_tid);
                if (t && t->state == THREAD_BLOCKED && t->wait_event == WAIT_IO) {
                    /* Part B policy: go to the back of the ready queue, no preemption */
                    t->state = THREAD_READY;
                    t->wait_event = WAIT_NONE;
                    t->saved_AC = 0;
                    sched_enqueue(t->tid);
                    proc_log_transition(t->pid, t->tid, THREAD_BLOCKED, THREAD_READY, "I/O completed");
                }
            }
            /* Start next queued I/O request if any */
            if (io_q_len > 0) {
                hw_io_start(io_device_time);
            }
            if (hw_is_idle()) {
                sched_dispatch(frame, NULL);
            }
            break;
        }

        case INT_MEMFAULT: {
            fault_count++;
            int fault_addr = hw_get_fault_address();
            int fault_pc = hw_get_fault_pc();
            if (curr_t) {
                struct pcb *p = proc_get(curr_t->pid);
                printf("[os] MEMFAULT: P%d.T%d at PC=0x%03X attempted illegal access to 0x%03X (limit 0x%03X)\n",
                       curr_t->pid, curr_t->tid, fault_pc, fault_addr, p ? p->limit : OS_LIMIT);
                proc_exit(curr_t->pid, -1, "memory fault");
                sched_set_running_tid(-1);
            } else {
                printf("[os] MEMFAULT in kernel mode at PC=0x%03X, addr=0x%03X\n", fault_pc, fault_addr);
            }
            sched_dispatch(frame, NULL);
            break;
        }

        case INT_ILLEGAL: {
            fault_count++;
            int fault_pc = hw_get_fault_pc();
            if (curr_t) {
                printf("[os] ILLEGAL instruction: P%d.T%d at PC=0x%03X\n",
                       curr_t->pid, curr_t->tid, fault_pc);
                proc_exit(curr_t->pid, -1, "illegal instruction");
                sched_set_running_tid(-1);
            } else {
                printf("[os] ILLEGAL instruction in kernel mode at PC=0x%03X\n", fault_pc);
            }
            sched_dispatch(frame, NULL);
            break;
        }

        default:
            printf("[os] unhandled interrupt type %d\n", type);
            break;
    }

    /* 3. Run Task C3 state invariant checker */
    check_invariants();
}

