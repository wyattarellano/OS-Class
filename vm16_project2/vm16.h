#ifndef VM16_H
#define VM16_H

#define MEM_SIZE 4096
#define OS_LIMIT 0x100
#define NUM_PARTITIONS 15
#define PARTITION_SIZE 256

/* Instruction opcodes */
#define HALT    0
#define LOAD    1
#define STORE   2
#define ADD     3
#define SUB     4
#define LOADI   5
#define JUMP    6
#define JZ      7
#define JNEG    8
#define SYSCALL 9
#define OUT     10

/* Interrupt types */
#define INT_SYSCALL  0
#define INT_ILLEGAL  1
#define INT_MEMFAULT 2
#define INT_TIMER    3
#define INT_IO       4
#define NUM_INTS     5

/* CPU modes */
#define USER_MODE   0
#define KERNEL_MODE 1

/* Build a 16-bit instruction */
#define INS(op, addr) (((op) << 12) | ((addr) & 0xFFF))

/* System Call Numbers */
#define SYS_EXIT          0
#define SYS_PRINT         1
#define SYS_NEWLINE       2
#define SYS_GETPID        3
#define SYS_FORK          4
#define SYS_WAIT          5
#define SYS_SLEEP         6
#define SYS_YIELD         7
#define SYS_IO            8
#define SYS_THREAD_CREATE 9
#define SYS_THREAD_EXIT   10
#define SYS_THREAD_JOIN   11
#define SYS_GETTID        12

/* Process & Thread States */
#define STATE_NEW     0
#define STATE_READY   1
#define STATE_RUNNING 2
#define STATE_BLOCKED 3
#define STATE_EXIT    4

/* Wait Events */
#define WAIT_NONE   0
#define WAIT_IO     1
#define WAIT_SLEEP  2
#define WAIT_CHILD  3
#define WAIT_THREAD 4

/* Capacity Limits */
#define MAX_PROCS 16
#define MAX_THREADS_PER_PROC 4
#define MAX_THREADS 64

/* Schedulers */
#define SCHED_FCFS 0
#define SCHED_RR   1

/* CPU register context passed to interrupt handler */
struct cpu_context {
    int PC;
    int AC;
    int MODE;
    int IE;
};

/* Thread states map directly to process states */
#define THREAD_NEW     STATE_NEW
#define THREAD_READY   STATE_READY
#define THREAD_RUNNING STATE_RUNNING
#define THREAD_BLOCKED STATE_BLOCKED
#define THREAD_EXIT    STATE_EXIT

#endif /* VM16_H */

