#include <stdio.h>
#include <string.h>
#include "vm16.h"
#include "programs.h"

/* Countdown - converted to logical addresses */
static const int countdown[] = {
    INS(LOADI, 5),        /* 0x000: AC = 5 */
    INS(STORE, 0x00A),    /* 0x001: count = AC */
    INS(LOAD, 0x00A),     /* 0x002: AC = count */
    INS(SYSCALL, SYS_PRINT),   /* 0x003: print AC */
    INS(SUB, 0x00B),      /* 0x004: AC = AC - 1 */
    INS(STORE, 0x00A),    /* 0x005: count = AC */
    INS(JZ, 0x008),       /* 0x006: if AC is 0 go to 0x008 */
    INS(JUMP, 0x002),     /* 0x007: go back to 0x002 */
    INS(SYSCALL, SYS_NEWLINE), /* 0x008: newline */
    INS(SYSCALL, SYS_EXIT),    /* 0x009: exit */
    0,                    /* 0x00A: count */
    1                     /* 0x00B: the number 1 */
};

/* Sum - converted to logical addresses */
static const int sum[] = {
    INS(LOADI, 0),        /* 0x000 */
    INS(STORE, 0x010),    /* 0x001: total = 0 */
    INS(LOADI, 10),       /* 0x002 */
    INS(STORE, 0x011),    /* 0x003: i = 10 */
    INS(LOAD, 0x010),     /* 0x004: AC = total */
    INS(ADD, 0x011),      /* 0x005: AC = total + i */
    INS(STORE, 0x010),    /* 0x006: total = AC */
    INS(LOAD, 0x011),     /* 0x007: AC = i */
    INS(SUB, 0x012),      /* 0x008: AC = i - 1 */
    INS(STORE, 0x011),    /* 0x009: i = AC */
    INS(JZ, 0x00C),       /* 0x00A: if i is 0 go to 0x00C */
    INS(JUMP, 0x004),     /* 0x00B: go back to 0x004 */
    INS(LOAD, 0x010),     /* 0x00C: AC = total */
    INS(SYSCALL, SYS_PRINT),   /* 0x00D: print */
    INS(SYSCALL, SYS_NEWLINE), /* 0x00E: newline */
    INS(SYSCALL, SYS_EXIT),    /* 0x00F: exit */
    0,                    /* 0x010: total */
    0,                    /* 0x011: i */
    1                     /* 0x012: the number 1 */
};

/* Fib - converted to logical addresses */
static const int fib[] = {
    INS(LOADI, 0),        /* 0x000 */
    INS(STORE, 0x015),    /* 0x001: a = 0 */
    INS(LOADI, 1),        /* 0x002 */
    INS(STORE, 0x016),    /* 0x003: b = 1 */
    INS(LOADI, 10),       /* 0x004 */
    INS(STORE, 0x017),    /* 0x005: n = 10 */
    INS(LOAD, 0x015),     /* 0x006: AC = a */
    INS(SYSCALL, SYS_PRINT),   /* 0x007: print a */
    INS(ADD, 0x016),      /* 0x008: AC = a + b */
    INS(STORE, 0x018),    /* 0x009: t = a + b */
    INS(LOAD, 0x016),     /* 0x00A */
    INS(STORE, 0x015),    /* 0x00B: a = b */
    INS(LOAD, 0x018),     /* 0x00C */
    INS(STORE, 0x016),    /* 0x00D: b = t */
    INS(LOAD, 0x017),     /* 0x00E */
    INS(SUB, 0x019),      /* 0x00F */
    INS(STORE, 0x017),    /* 0x010: n = n - 1 */
    INS(JZ, 0x013),       /* 0x011: if n is 0 go to 0x013 */
    INS(JUMP, 0x006),     /* 0x012: go back to 0x006 */
    INS(SYSCALL, SYS_NEWLINE), /* 0x013: newline */
    INS(SYSCALL, SYS_EXIT),    /* 0x014: exit */
    0,                    /* 0x015: a */
    0,                    /* 0x016: b */
    0,                    /* 0x017: n */
    0,                    /* 0x018: t */
    1                     /* 0x019: the number 1 */
};

/* Illegal output (privilege violation) */
static const int illegal_output[] = {
    INS(LOADI, 7),
    INS(OUT, 0),
    INS(SYSCALL, SYS_EXIT)
};

/* Illegal memory: accesses logical address 0x100 >= LIMIT (256) */
static const int illegal_memory[] = {
    INS(LOADI, 9),
    INS(STORE, 0x100),    /* 0x100 is 256, outside partition limit [0, 255] */
    INS(SYSCALL, SYS_EXIT)
};

/* Long loop: the printed 100 is computed by the loop, so it is only right
   if every timer interrupt preserved the program's state */
static const int longloop[] = {
    INS(LOADI, 0),        /* 0x000 */
    INS(STORE, 0x00B),    /* 0x001: n = 0 */
    INS(LOAD, 0x00B),     /* 0x002: AC = n */
    INS(ADD, 0x00C),      /* 0x003: AC = n + 1 */
    INS(STORE, 0x00B),    /* 0x004: n = AC */
    INS(SUB, 0x00D),      /* 0x005: AC = n - 100 */
    INS(JNEG, 0x002),     /* 0x006: if n < 100 go back to 0x002 */
    INS(LOAD, 0x00B),     /* 0x007: AC = n */
    INS(SYSCALL, SYS_PRINT),   /* 0x008: print */
    INS(SYSCALL, SYS_NEWLINE), /* 0x009: newline */
    INS(SYSCALL, SYS_EXIT),    /* 0x00A: exit */
    0,                    /* 0x00B: n */
    1,                    /* 0x00C: the number 1 */
    100                   /* 0x00D: the limit */
};

/* Unused opcode: raises ILLEGAL */
static const int illegal_opcode[] = {
    INS(LOADI, 1),
    INS(0xB, 0),
    INS(SYSCALL, SYS_EXIT)
};

/* Test F: partition 1 would read partition 2 without the LIMIT check */
static const int peek_next[] = {
    INS(LOAD, 0x100),
    INS(SYSCALL, SYS_EXIT)
};

/* Test C: AC is live across several instructions; prints 350 */
static const int acc_up[] = {
    INS(LOAD, 0x00E),     /* 0x000: AC = x */
    INS(ADD, 0x011),      /* 0x001: AC + 7 */
    INS(ADD, 0x011),      /* 0x002: AC + 7 */
    INS(SUB, 0x011),      /* 0x003: AC - 7 */
    INS(STORE, 0x00E),    /* 0x004: x = AC */
    INS(LOAD, 0x00F),     /* 0x005: n = n - 1 */
    INS(SUB, 0x010),      /* 0x006 */
    INS(STORE, 0x00F),    /* 0x007 */
    INS(JZ, 0x00A),       /* 0x008 */
    INS(JUMP, 0x000),     /* 0x009 */
    INS(LOAD, 0x00E),     /* 0x00A: print x */
    INS(SYSCALL, SYS_PRINT),   /* 0x00B */
    INS(SYSCALL, SYS_NEWLINE), /* 0x00C */
    INS(SYSCALL, SYS_EXIT),    /* 0x00D */
    0,                    /* 0x00E: x */
    50,                   /* 0x00F: n */
    1,                    /* 0x010: the number 1 */
    7                     /* 0x011: the step */
};

/* Test C: AC is live across several instructions; prints 550 */
static const int acc_down[] = {
    INS(LOAD, 0x00E),     /* 0x000: AC = x */
    INS(SUB, 0x011),      /* 0x001: AC - 9 */
    INS(SUB, 0x011),      /* 0x002: AC - 9 */
    INS(ADD, 0x011),      /* 0x003: AC + 9 */
    INS(STORE, 0x00E),    /* 0x004: x = AC */
    INS(LOAD, 0x00F),     /* 0x005: n = n - 1 */
    INS(SUB, 0x010),      /* 0x006 */
    INS(STORE, 0x00F),    /* 0x007 */
    INS(JZ, 0x00A),       /* 0x008 */
    INS(JUMP, 0x000),     /* 0x009 */
    INS(LOAD, 0x00E),     /* 0x00A: print x */
    INS(SYSCALL, SYS_PRINT),   /* 0x00B */
    INS(SYSCALL, SYS_NEWLINE), /* 0x00C */
    INS(SYSCALL, SYS_EXIT),    /* 0x00D */
    1000,                 /* 0x00E: x */
    50,                   /* 0x00F: n */
    1,                    /* 0x010: the number 1 */
    9                     /* 0x011: the step */
};

/* Sleeps for 10 cycles, then prints 3 */
static const int sleeper[] = {
    INS(LOADI, 10),
    INS(SYSCALL, SYS_SLEEP),
    INS(LOADI, 3),
    INS(SYSCALL, SYS_PRINT),
    INS(SYSCALL, SYS_NEWLINE),
    INS(LOADI, 0),
    INS(SYSCALL, SYS_EXIT)
};

/* Collects one child, then a second WAIT has no child left: prints 42 -1 */
static const int waitdemo[] = {
    INS(SYSCALL, SYS_FORK),    /* 0x000 */
    INS(JZ, 0x00A),            /* 0x001: child */
    INS(LOADI, 0),             /* 0x002 */
    INS(SYSCALL, SYS_WAIT),    /* 0x003: 42 */
    INS(SYSCALL, SYS_PRINT),   /* 0x004 */
    INS(LOADI, 0),             /* 0x005 */
    INS(SYSCALL, SYS_WAIT),    /* 0x006: -1 */
    INS(SYSCALL, SYS_PRINT),   /* 0x007 */
    INS(SYSCALL, SYS_NEWLINE), /* 0x008 */
    INS(SYSCALL, SYS_EXIT),    /* 0x009 */
    INS(LOADI, 42),            /* 0x00A: child */
    INS(SYSCALL, SYS_EXIT)     /* 0x00B */
};

/* E3 case 1: the child exits while the parent is busy, so ps shows a zombie */
static const int zombie[] = {
    INS(SYSCALL, SYS_FORK),    /* 0x000 */
    INS(JZ, 0x00D),            /* 0x001: child */
    INS(LOAD, 0x00F),          /* 0x002: spin */
    INS(SUB, 0x010),           /* 0x003 */
    INS(STORE, 0x00F),         /* 0x004 */
    INS(JZ, 0x007),            /* 0x005 */
    INS(JUMP, 0x002),          /* 0x006 */
    INS(LOADI, 0),             /* 0x007 */
    INS(SYSCALL, SYS_WAIT),    /* 0x008: 5 */
    INS(SYSCALL, SYS_PRINT),   /* 0x009 */
    INS(SYSCALL, SYS_NEWLINE), /* 0x00A */
    INS(LOADI, 0),             /* 0x00B */
    INS(SYSCALL, SYS_EXIT),    /* 0x00C */
    INS(LOADI, 5),             /* 0x00D: child */
    INS(SYSCALL, SYS_EXIT),    /* 0x00E */
    40,                        /* 0x00F: spin count */
    1                          /* 0x010: the number 1 */
};

/* E3 case 2: the parent exits first; the child keeps running with PPID 0 */
static const int orphan[] = {
    INS(SYSCALL, SYS_FORK),    /* 0x000 */
    INS(JZ, 0x004),            /* 0x001: child */
    INS(LOADI, 0),             /* 0x002 */
    INS(SYSCALL, SYS_EXIT),    /* 0x003: parent exits */
    INS(LOAD, 0x00E),          /* 0x004: child spins */
    INS(SUB, 0x00F),           /* 0x005 */
    INS(STORE, 0x00E),         /* 0x006 */
    INS(JZ, 0x009),            /* 0x007 */
    INS(JUMP, 0x004),          /* 0x008 */
    INS(LOADI, 8),             /* 0x009 */
    INS(SYSCALL, SYS_PRINT),   /* 0x00A */
    INS(SYSCALL, SYS_NEWLINE), /* 0x00B */
    INS(LOADI, 0),             /* 0x00C */
    INS(SYSCALL, SYS_EXIT),    /* 0x00D */
    30,                        /* 0x00E: spin count */
    1                          /* 0x00F: the number 1 */
};

/* E3 case 3: forks without ever waiting until FORK fails, then prints -1 */
static const int forkfull[] = {
    INS(SYSCALL, SYS_FORK),    /* 0x000 */
    INS(JZ, 0x007),            /* 0x001: child */
    INS(JNEG, 0x004),          /* 0x002: FORK failed */
    INS(JUMP, 0x000),          /* 0x003 */
    INS(SYSCALL, SYS_PRINT),   /* 0x004: prints -1 */
    INS(SYSCALL, SYS_NEWLINE), /* 0x005 */
    INS(SYSCALL, SYS_EXIT),    /* 0x006 */
    INS(LOADI, 0),             /* 0x007: child */
    INS(SYSCALL, SYS_EXIT)     /* 0x008 */
};

/* Fork demonstration from Task E2 */
static const int forkdemo[] = {
    INS(SYSCALL, SYS_FORK),    /* 0x000: parent: AC = child PID; child: AC = 0 */
    INS(JZ, 0x006),             /* 0x001: child jumps to 0x006 */
    INS(SYSCALL, SYS_WAIT),    /* 0x002: parent waits; AC = exit status */
    INS(SYSCALL, SYS_PRINT),   /* 0x003: prints 42 */
    INS(SYSCALL, SYS_NEWLINE), /* 0x004 */
    INS(SYSCALL, SYS_EXIT),    /* 0x005: parent exits with status 42 */
    INS(LOADI, 7),              /* 0x006: child starts here */
    INS(SYSCALL, SYS_PRINT),   /* 0x007: prints 7 */
    INS(LOADI, 42),             /* 0x008 */
    INS(SYSCALL, SYS_EXIT)     /* 0x009: child exits with status 42 */
};

/* Thread demonstration (Task G3). T1 adds to a shared variable, T2 prints
   it several times, and T3 blocks on I/O while T1 and T2 keep running. */
#define TD_T2      0x019
#define TD_T3      0x022
#define TD_SHARED  0x027
#define TD_TID2    0x028
#define TD_TID3    0x029
#define TD_I1      0x02A
#define TD_I2      0x02B
#define TD_ONE     0x02C
#define TD_TEN     0x02D
static const int threaddemo[] = {
    INS(LOADI, TD_T2),                /* 0x000: create T2 */
    INS(SYSCALL, SYS_THREAD_CREATE),  /* 0x001 */
    INS(STORE, TD_TID2),              /* 0x002: remember its thread ID */
    INS(LOADI, TD_T3),                /* 0x003: create T3 */
    INS(SYSCALL, SYS_THREAD_CREATE),  /* 0x004 */
    INS(STORE, TD_TID3),              /* 0x005 */
    INS(LOADI, 0),                    /* 0x006 */
    INS(STORE, TD_SHARED),            /* 0x007: shared = 0 */
    INS(LOAD, TD_SHARED),             /* 0x008: T1 loop: shared += 10 */
    INS(ADD, TD_TEN),                 /* 0x009 */
    INS(STORE, TD_SHARED),            /* 0x00A */
    INS(LOAD, TD_I1),                 /* 0x00B */
    INS(SUB, TD_ONE),                 /* 0x00C */
    INS(STORE, TD_I1),                /* 0x00D */
    INS(JZ, 0x010),                   /* 0x00E */
    INS(JUMP, 0x008),                 /* 0x00F */
    INS(LOAD, TD_TID2),               /* 0x010: join T2 */
    INS(SYSCALL, SYS_THREAD_JOIN),    /* 0x011 */
    INS(LOAD, TD_TID3),               /* 0x012: join T3 */
    INS(SYSCALL, SYS_THREAD_JOIN),    /* 0x013 */
    INS(LOAD, TD_SHARED),             /* 0x014: prints 200 */
    INS(SYSCALL, SYS_PRINT),          /* 0x015 */
    INS(SYSCALL, SYS_NEWLINE),        /* 0x016 */
    INS(LOADI, 0),                    /* 0x017 */
    INS(SYSCALL, SYS_EXIT),           /* 0x018 */

    INS(LOAD, TD_SHARED),             /* 0x019: T2 loop: print shared */
    INS(SYSCALL, SYS_PRINT),          /* 0x01A */
    INS(SYSCALL, SYS_NEWLINE),        /* 0x01B */
    INS(LOAD, TD_I2),                 /* 0x01C */
    INS(SUB, TD_ONE),                 /* 0x01D */
    INS(STORE, TD_I2),                /* 0x01E */
    INS(JZ, 0x021),                   /* 0x01F */
    INS(JUMP, TD_T2),                 /* 0x020 */
    INS(SYSCALL, SYS_THREAD_EXIT),    /* 0x021 */

    INS(SYSCALL, SYS_IO),             /* 0x022: T3 blocks on I/O */
    INS(LOADI, 777),                  /* 0x023 */
    INS(SYSCALL, SYS_PRINT),          /* 0x024 */
    INS(SYSCALL, SYS_NEWLINE),        /* 0x025 */
    INS(SYSCALL, SYS_THREAD_EXIT),    /* 0x026 */

    0,                                /* 0x027: shared */
    0,                                /* 0x028: T2's thread ID */
    0,                                /* 0x029: T3's thread ID */
    20,                               /* 0x02A: T1 loop count */
    5,                                /* 0x02B: T2 loop count */
    1,                                /* 0x02C: the number 1 */
    10                                /* 0x02D: the number 10 */
};

/* Experiment G: two workers as child processes. The parent prints their
   exit statuses, then its own copy of V1, which FORK isolation leaves at 0.
   With fail = 1, worker 2 faults at once. */
#define FORK_WORKERS(fail) {                                                  \
    INS(SYSCALL, SYS_FORK),    /* 0x000 */                                    \
    INS(JZ, 0x00F),            /* 0x001: worker 1 */                          \
    INS(SYSCALL, SYS_FORK),    /* 0x002 */                                    \
    INS(JZ, 0x019),            /* 0x003: worker 2 */                          \
    INS(LOADI, 0),             /* 0x004 */                                    \
    INS(SYSCALL, SYS_WAIT),    /* 0x005 */                                    \
    INS(SYSCALL, SYS_PRINT),   /* 0x006 */                                    \
    INS(LOADI, 0),             /* 0x007 */                                    \
    INS(SYSCALL, SYS_WAIT),    /* 0x008 */                                    \
    INS(SYSCALL, SYS_PRINT),   /* 0x009 */                                    \
    INS(SYSCALL, SYS_NEWLINE), /* 0x00A */                                    \
    INS(LOAD, 0x026),          /* 0x00B: the parent's V1 */                   \
    INS(SYSCALL, SYS_PRINT),   /* 0x00C */                                    \
    INS(SYSCALL, SYS_NEWLINE), /* 0x00D */                                    \
    INS(SYSCALL, SYS_EXIT),    /* 0x00E */                                    \
    INS(LOAD, 0x026),          /* 0x00F: worker 1 counts V1 to 30 */          \
    INS(ADD, 0x02A),           /* 0x010 */                                    \
    INS(STORE, 0x026),         /* 0x011 */                                    \
    INS(LOAD, 0x028),          /* 0x012 */                                    \
    INS(SUB, 0x02A),           /* 0x013 */                                    \
    INS(STORE, 0x028),         /* 0x014 */                                    \
    INS(JZ, 0x017),            /* 0x015 */                                    \
    INS(JUMP, 0x00F),          /* 0x016 */                                    \
    INS(LOAD, 0x026),          /* 0x017 */                                    \
    INS(SYSCALL, SYS_EXIT),    /* 0x018: exit status 30 */                    \
    INS(LOAD, 0x02B),          /* 0x019: worker 2 */                          \
    INS(JZ, 0x01C),            /* 0x01A */                                    \
    INS(STORE, 0x100),         /* 0x01B: the fault */                         \
    INS(LOAD, 0x027),          /* 0x01C: counts V2 to 20 */                   \
    INS(ADD, 0x02A),           /* 0x01D */                                    \
    INS(STORE, 0x027),         /* 0x01E */                                    \
    INS(LOAD, 0x029),          /* 0x01F */                                    \
    INS(SUB, 0x02A),           /* 0x020 */                                    \
    INS(STORE, 0x029),         /* 0x021 */                                    \
    INS(JZ, 0x024),            /* 0x022 */                                    \
    INS(JUMP, 0x01C),          /* 0x023 */                                    \
    INS(LOAD, 0x027),          /* 0x024 */                                    \
    INS(SYSCALL, SYS_EXIT),    /* 0x025: exit status 20 */                    \
    0,                         /* 0x026: V1 */                                \
    0,                         /* 0x027: V2 */                                \
    30,                        /* 0x028: N1 */                                \
    20,                        /* 0x029: N2 */                                \
    1,                         /* 0x02A: the number 1 */                      \
    (fail)                     /* 0x02B: fail flag */                         \
}

/* Experiment G: the same two workers as threads. They share V1 and V2, so
   the main thread prints 30 20. With fail = 1, the whole process ends. */
#define THREAD_WORKERS(fail) {                                                \
    INS(LOADI, 0x011),                /* 0x000: create worker 1 */            \
    INS(SYSCALL, SYS_THREAD_CREATE),  /* 0x001 */                             \
    INS(STORE, 0x02C),                /* 0x002 */                             \
    INS(LOADI, 0x01A),                /* 0x003: create worker 2 */            \
    INS(SYSCALL, SYS_THREAD_CREATE),  /* 0x004 */                             \
    INS(STORE, 0x02D),                /* 0x005 */                             \
    INS(LOAD, 0x02C),                 /* 0x006: join worker 1 */              \
    INS(SYSCALL, SYS_THREAD_JOIN),    /* 0x007 */                             \
    INS(LOAD, 0x02D),                 /* 0x008: join worker 2 */              \
    INS(SYSCALL, SYS_THREAD_JOIN),    /* 0x009 */                             \
    INS(LOAD, 0x026),                 /* 0x00A: print V1 */                   \
    INS(SYSCALL, SYS_PRINT),          /* 0x00B */                             \
    INS(LOAD, 0x027),                 /* 0x00C: print V2 */                   \
    INS(SYSCALL, SYS_PRINT),          /* 0x00D */                             \
    INS(SYSCALL, SYS_NEWLINE),        /* 0x00E */                             \
    INS(LOADI, 0),                    /* 0x00F */                             \
    INS(SYSCALL, SYS_EXIT),           /* 0x010 */                             \
    INS(LOAD, 0x026),                 /* 0x011: worker 1 counts V1 to 30 */   \
    INS(ADD, 0x02A),                  /* 0x012 */                             \
    INS(STORE, 0x026),                /* 0x013 */                             \
    INS(LOAD, 0x028),                 /* 0x014 */                             \
    INS(SUB, 0x02A),                  /* 0x015 */                             \
    INS(STORE, 0x028),                /* 0x016 */                             \
    INS(JZ, 0x019),                   /* 0x017 */                             \
    INS(JUMP, 0x011),                 /* 0x018 */                             \
    INS(SYSCALL, SYS_THREAD_EXIT),    /* 0x019 */                             \
    INS(LOAD, 0x02B),                 /* 0x01A: worker 2 */                   \
    INS(JZ, 0x01D),                   /* 0x01B */                             \
    INS(STORE, 0x100),                /* 0x01C: the fault */                  \
    INS(LOAD, 0x027),                 /* 0x01D: counts V2 to 20 */            \
    INS(ADD, 0x02A),                  /* 0x01E */                             \
    INS(STORE, 0x027),                /* 0x01F */                             \
    INS(LOAD, 0x029),                 /* 0x020 */                             \
    INS(SUB, 0x02A),                  /* 0x021 */                             \
    INS(STORE, 0x029),                /* 0x022 */                             \
    INS(JZ, 0x025),                   /* 0x023 */                             \
    INS(JUMP, 0x01D),                 /* 0x024 */                             \
    INS(SYSCALL, SYS_THREAD_EXIT),    /* 0x025 */                             \
    0,                                /* 0x026: V1 */                         \
    0,                                /* 0x027: V2 */                         \
    30,                               /* 0x028: N1 */                         \
    20,                               /* 0x029: N2 */                         \
    1,                                /* 0x02A: the number 1 */               \
    (fail),                           /* 0x02B: fail flag */                  \
    0,                                /* 0x02C: worker 1's thread ID */       \
    0                                 /* 0x02D: worker 2's thread ID */       \
}

static const int forkwork[] = FORK_WORKERS(0);
static const int forkwork_fail[] = FORK_WORKERS(1);
static const int threadwork[] = THREAD_WORKERS(0);
static const int threadwork_fail[] = THREAD_WORKERS(1);

/* I/O-bound program for Test H: prints and blocks on I/O three times */
static const int iobound[] = {
    INS(LOAD, 0x00B),          /* 0x000: AC = n */
    INS(SYSCALL, SYS_PRINT),   /* 0x001 */
    INS(SYSCALL, SYS_IO),      /* 0x002: block for I/O */
    INS(LOAD, 0x00B),          /* 0x003: n = n - 1 */
    INS(SUB, 0x00C),           /* 0x004 */
    INS(STORE, 0x00B),         /* 0x005 */
    INS(JZ, 0x008),            /* 0x006 */
    INS(JUMP, 0x000),          /* 0x007 */
    INS(SYSCALL, SYS_NEWLINE), /* 0x008 */
    INS(LOADI, 0),             /* 0x009 */
    INS(SYSCALL, SYS_EXIT),    /* 0x00A */
    3,                         /* 0x00B: n */
    1                          /* 0x00C: the number 1 */
};

static const struct program_entry builtin_programs[] = {
    { "countdown", countdown, sizeof(countdown) / sizeof(int) },
    { "sum", sum, sizeof(sum) / sizeof(int) },
    { "fib", fib, sizeof(fib) / sizeof(int) },
    { "illegal_output", illegal_output, sizeof(illegal_output) / sizeof(int) },
    { "illegal_opcode", illegal_opcode, sizeof(illegal_opcode) / sizeof(int) },
    { "illegal_op", illegal_opcode, sizeof(illegal_opcode) / sizeof(int) },
    { "badout", illegal_output, sizeof(illegal_output) / sizeof(int) },
    { "illegal_memory", illegal_memory, sizeof(illegal_memory) / sizeof(int) },
    { "illegal_mem", illegal_memory, sizeof(illegal_memory) / sizeof(int) },
    { "longloop", longloop, sizeof(longloop) / sizeof(int) },
    { "forkdemo", forkdemo, sizeof(forkdemo) / sizeof(int) },
    { "threaddemo", threaddemo, sizeof(threaddemo) / sizeof(int) },
    { "iobound", iobound, sizeof(iobound) / sizeof(int) },
    { "peek_next", peek_next, sizeof(peek_next) / sizeof(int) },
    { "acc_up", acc_up, sizeof(acc_up) / sizeof(int) },
    { "acc_down", acc_down, sizeof(acc_down) / sizeof(int) },
    { "sleeper", sleeper, sizeof(sleeper) / sizeof(int) },
    { "waitdemo", waitdemo, sizeof(waitdemo) / sizeof(int) },
    { "zombie", zombie, sizeof(zombie) / sizeof(int) },
    { "orphan", orphan, sizeof(orphan) / sizeof(int) },
    { "forkfull", forkfull, sizeof(forkfull) / sizeof(int) },
    { "forkwork", forkwork, sizeof(forkwork) / sizeof(int) },
    { "forkwork_fail", forkwork_fail, sizeof(forkwork_fail) / sizeof(int) },
    { "threadwork", threadwork, sizeof(threadwork) / sizeof(int) },
    { "threadwork_fail", threadwork_fail, sizeof(threadwork_fail) / sizeof(int) }
};

#define NUM_BUILTINS (sizeof(builtin_programs) / sizeof(builtin_programs[0]))

/* Purpose: Find a built-in program by name, or return NULL
Signature:const char* -> const struct program_entry* */
const struct program_entry *programs_find(const char *name)
{
    if (!name)
        return NULL;
    for (size_t i = 0; i < NUM_BUILTINS; i++) {
        if (strcmp(builtin_programs[i].name, name) == 0)
            return &builtin_programs[i];
    }
    return NULL;
}

/* Purpose: Build a program of exactly n instructions and return its length, or 0
Signature:int int* -> int */
int programs_make_burst(int n, int *out_buffer)
{
    if (n < 1 || n > BURST_MAX || !out_buffer)
        return 0;

    /* Make exactly n instructions ending with SYSCALL 0 */
    /* Alternate LOADI and STORE instructions */
    for (int i = 0; i < n - 1; i++) {
        if ((i % 2) == 0)
            out_buffer[i] = INS(LOADI, i + 1);
        else
            out_buffer[i] = INS(STORE, 0x0FF); /* last word of the partition; a burst never reaches it */
    }
    out_buffer[n - 1] = INS(SYSCALL, SYS_EXIT);
    return n;
}

/* Purpose: Print the names of the built-in programs
Signature:void -> void */
void programs_list(void)
{
    for (size_t i = 0; i < NUM_BUILTINS; i++) {
        printf(" %s", builtin_programs[i].name);
    }
    printf("\n");
}

