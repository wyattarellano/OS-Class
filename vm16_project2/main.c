#include <stdio.h>
#include <string.h>
#include "vm16.h"
#include "hw.h"
#include "proc.h"
#include "sched.h"
#include "os.h"
#include "programs.h"
#include "shell.h"

/* Purpose: Start VM-16 in shell, script file, or single-program mode
Signature:int char*[] -> int */
int main(int argc, char *argv[])
{
    hw_init();
    proc_init();
    sched_init();
    os_init();
    shell_init();

    /* Interactive shell mode */
    if (argc == 1) {
        printf("[boot] VM-16: 4096 words, OS 0x000-0x0FF, 15 partitions of 256 words\n");
        printf("[boot] scheduler: Round Robin, quantum 5 instructions\n");
        shell_interactive();
        return 0;
    }

    /* Script file mode: ./vm16 -f <file> */
    if (strcmp(argv[1], "-f") == 0 && argc >= 3) {
        printf("[boot] VM-16: 4096 words, OS 0x000-0x0FF, 15 partitions of 256 words\n");
        printf("[boot] executing script file '%s'\n", argv[2]);
        shell_run_file(argv[2]);
        return 0;
    }

    /* Single-program mode: ./vm16 <program> [--trace] */
    char *prog_name = NULL;
    int trace = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--trace") == 0)
            trace = 1;
        else
            prog_name = argv[i];
    }

    if (!prog_name) {
        printf("usage: ./vm16 [<program> [--trace] | -f <script>]\n");
        printf("programs:");
        programs_list();
        return 1;
    }

    const struct program_entry *prog = programs_find(prog_name);
    if (!prog) {
        printf("unknown program '%s'\n", prog_name);
        return 1;
    }

    /* Configure for single program execution */
    proc_set_log(0); /* Clean output for single-program mode */
    hw_set_trace(trace);
    sched_set_policy(SCHED_FCFS, 20);   /* one program, timer every 20 as in Project 1 */

    printf("[boot] memory 4096 words, timer every 20 instructions\n");
    printf("[boot] loaded '%s' at partition 1 (BASE=0x100), switching to user mode\n", prog_name);

    int pid = proc_create(prog->name, prog->code, prog->length, 0);
    if (pid <= 0)
        return 1;

    struct pcb *p = proc_get(pid);
    sched_enqueue(p->thread_ids[0]);
    sched_kickoff();

    /* Run until process finishes */
    while (proc_count_active() > 0 && !hw_is_halted()) {
        hw_cycle();
    }

    if (os_get_fault_count() == 0) {
        long instr = hw_get_user_instructions();
        long timers = os_get_timer_count();
        long calls = os_get_syscall_count();
        printf("[os] program exited: %ld instruction%s, %ld timer interrupt%s, %ld system call%s\n",
               instr, instr == 1 ? "" : "s", timers, timers == 1 ? "" : "s",
               calls, calls == 1 ? "" : "s");
    }

    return 0;
}

