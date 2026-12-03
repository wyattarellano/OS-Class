# VM-16 Project 2: changes and design notes

## Build and test (in Cygwin)

    make clean && make
    bash tests/run_tests.sh
    bash tests/run_experiments.sh

Test scripts are saved in `tests/scripts`, actual output in `tests/results`
(`SUMMARY.txt` lists pass/fail), and experiment output in `tests/experiments`.

## Bugs fixed

| Area | Problem | Fix |
|---|---|---|
| Ready queue | Ran off the end of its array | Queue shifts down on removal; holds each thread at most once |
| I/O queue | Same overflow; could restart the device early | Same queue approach; only the first request starts the device |
| Idle CPU | Timer did not run while idle, so SLEEP and late arrivals hung | Timer ticks on idle cycles |
| Switch cost | Switches after EXIT or blocking were not counted or charged | Scheduler remembers the last thread and process to run |
| CPU time | Counted interrupts instead of instructions | Charged from the instruction counter at each interrupt |
| Waiting time | Derived from the wrong CPU time; included blocked time | Measured directly as time in the Ready state |
| Timer | An old expiry could preempt the next thread after 1 instruction | Reloading the timer clears it; all pending interrupts are handled in one cycle |
| WAIT | Never freed the zombie; blocked on a PID that was not a child | Collecting frees the PCB; non-children return -1 |
| PCB state | Stayed RUNNING when its only thread blocked | State is updated on every block |
| `make_burst` | Overwrote its own code above 80 instructions | Stores to the last word of the partition |
| `at` arrivals | Arrival time moved later when a switch delayed creation | Arrival is the requested time |
| Exited threads | Could stay in a queue | Removed from the ready and I/O queues |

## Added

- Process and thread IDs on each trace line; AC is shown after the instruction, as in Project 1.
- Single-program mode uses a 20-instruction timer and prints the Project 1 summary line.
- Programs: `illegal_opcode`, `peek_next`, `acc_up`, `acc_down`, `sleeper`, `waitdemo`, `zombie`,
  `orphan`, `forkfull`, `forkwork`, `forkwork_fail`, `threadwork`, `threadwork_fail`.
- `longloop` now prints a value its loop computed. `threaddemo` now uses the returned thread IDs,
  and T1 and T2 keep running while T3 is blocked.
- Input checks for `sched rr`, `set`, THREAD_CREATE (start address) and THREAD_JOIN (joining itself).
- `go` prints a message if it stops with work unfinished.

## Design decisions to justify in the report

- **I/O completion:** the thread goes to the back of the ready queue and does not preempt.
- **Zombies:** a process with a live parent keeps its PCB until WAIT collects it. Its partition is freed at exit.
- **Orphans:** children of an exited parent get PPID 0. A process with PPID 0 is freed as soon as it exits,
  because nothing can collect it. `stats` keeps its numbers.
- **Full tables:** FORK returns -1. `run` prints an error.
- **Context-switch overhead:** a change of thread costs 2 cycles between processes and 1 within a process,
  including after EXIT, blocking or idle. Rerunning the same thread costs nothing.
- **Waiting time:** switch overhead counts as waiting, because the next thread is still Ready.
- **Same-time events:** at t=5 P1's quantum expires first, so P1 joins the queue before the arriving P4.
- **Limit:** a process can create 4 threads in its lifetime; exited threads' slots are not reused.

## Hand calculation for Experiment D (default overhead)

FCFS: P1 0-30, P2 32-44, P3 46-66, P4 68-76. Total 76 cycles, 3 switches.

RR(5), as `start-end`:
P1 0-5, P2 7-12, P3 14-19, P1 21-26, P4 28-33, P2 35-40, P3 42-47, P1 49-54,
P4 56-59 (done), P2 61-63 (done), P3 65-70, P1 72-77, P3 79-84 (done), P1 86-96 (done).
Total 96 cycles, 13 switches. The simulator matches both schedules (tests T6 and T7).
