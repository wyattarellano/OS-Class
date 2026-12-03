#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vm16.h"
#include "hw.h"
#include "proc.h"
#include "sched.h"
#include "os.h"
#include "programs.h"
#include "shell.h"

struct delayed_job {
    long run_time;
    char cmd[128];
    int executed;
};

#define MAX_JOBS 32
static struct delayed_job delayed_jobs[MAX_JOBS];
static int num_jobs = 0;
static long job_arrival = -1;   /* arrival time of the "at" job now starting */

/* Purpose: Clear the list of delayed jobs
Signature:void -> void */
void shell_init(void)
{
    num_jobs = 0;
    memset(delayed_jobs, 0, sizeof(delayed_jobs));
}

/* Purpose: Run each "at" job whose time has come
Signature:void -> void */
static void check_delayed_jobs(void)
{
    long now = hw_clock();
    for (int i = 0; i < num_jobs; i++) {
        if (!delayed_jobs[i].executed && now >= delayed_jobs[i].run_time) {
            delayed_jobs[i].executed = 1;
            char temp[128];
            memset(temp, 0, sizeof(temp));
            strncpy(temp, delayed_jobs[i].cmd, sizeof(temp) - 1);
            job_arrival = delayed_jobs[i].run_time;
            shell_execute_line(temp);
            job_arrival = -1;
        }
    }
}

/* Purpose: Return 1 if processes or delayed jobs remain
Signature:void -> int */
static int has_pending_work(void)
{
    /* Check active processes */
    if (proc_count_active() > 0)
        return 1;
    /* Check pending delayed jobs */
    for (int i = 0; i < num_jobs; i++) {
        if (!delayed_jobs[i].executed)
            return 1;
    }
    return 0;
}

/* Purpose: Run the given number of cycles
Signature:long -> void */
static void run_cycles(long count)
{
    sched_kickoff();
    for (long i = 0; i < count; i++) {
        check_delayed_jobs();
        if (hw_is_halted())
            break;
        hw_cycle();
    }
}

/* Purpose: Create a process and add its main thread to the ready queue
Signature:const char* const int[] int -> void */
static void start_process(const char *name, const int code[], int len)
{
    int pid = proc_create(name, code, len, 0);
    if (pid > 0) {
        struct pcb *pcb = proc_get(pid);
        if (job_arrival >= 0)
            proc_set_arrival(pid, job_arrival);
        if (pcb && pcb->num_threads > 0)
            sched_enqueue(pcb->thread_ids[0]);
    }
}

/* Purpose: Run one command and return 1 if the shell should quit
Signature:char* -> int */
int shell_execute_line(char *line)
{
    char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0' || *p == '\n' || *p == '#')
        return 0;

    /* Remove trailing newline */
    char *nl = strchr(p, '\n');
    if (nl) *nl = '\0';

    char cmd[32];
    char arg1[64];
    char arg2[64];
    char arg3[64];
    cmd[0] = arg1[0] = arg2[0] = arg3[0] = '\0';

    int tokens = sscanf(p, "%31s %63s %63s %63s", cmd, arg1, arg2, arg3);

    /* Command: at <t> run <program> */
    if (strcmp(cmd, "at") == 0) {
        long t = atol(arg1);
        char *run_part = strstr(p, "run");
        if (run_part && num_jobs < MAX_JOBS) {
            delayed_jobs[num_jobs].run_time = t;
            strncpy(delayed_jobs[num_jobs].cmd, run_part, sizeof(delayed_jobs[num_jobs].cmd) - 1);
            delayed_jobs[num_jobs].executed = 0;
            num_jobs++;
            printf("[os] scheduled '%s' at t=%ld\n", run_part, t);
            return 0;
        } else {
            printf("[os] invalid 'at' syntax: at <t> run <program>\n");
            return 0;
        }
    }

    /* Command: run <program> or run burst <n> */
    if (strcmp(cmd, "run") == 0) {
        if (strcmp(arg1, "burst") == 0) {
            int n = atoi(arg2);
            int burst_code[BURST_MAX];
            int len = programs_make_burst(n, burst_code);
            if (len > 0) {
                char bname[32];
                snprintf(bname, sizeof(bname), "burst_%d", n);
                start_process(bname, burst_code, len);
            } else {
                printf("[os] invalid burst size: %d (max %d)\n", n, BURST_MAX);
            }
            return 0;
        }

        const struct program_entry *prog = programs_find(arg1);
        if (prog) {
            start_process(prog->name, prog->code, prog->length);
        } else {
            printf("[os] unknown program '%s'. Available programs:", arg1);
            programs_list();
        }
        return 0;
    }

    /* Command: ps */
    if (strcmp(cmd, "ps") == 0) {
        sched_account_cpu();
        proc_print_ps();
        return 0;
    }

    /* Command: go */
    if (strcmp(cmd, "go") == 0) {
        long max_limit = 100000;
        long step_count = 0;
        sched_kickoff();
        while (has_pending_work() && !hw_is_halted() && step_count < max_limit) {
            check_delayed_jobs();
            hw_cycle();
            step_count++;
        }
        if (step_count >= max_limit && has_pending_work())
            printf("[os] go stopped after %ld cycles with work still unfinished\n", max_limit);
        return 0;
    }

    /* Command: step <n> */
    if (strcmp(cmd, "step") == 0) {
        long n = (tokens >= 2) ? atol(arg1) : 1;
        run_cycles(n);
        return 0;
    }

    /* Command: sched fcfs / sched rr <n> */
    if (strcmp(cmd, "sched") == 0) {
        if (strcmp(arg1, "fcfs") == 0) {
            sched_set_policy(SCHED_FCFS, 20);
            printf("[os] scheduler set to FCFS\n");
        } else if (strcmp(arg1, "rr") == 0) {
            int q = (tokens >= 3) ? atoi(arg2) : 5;
            if (q <= 0) {
                printf("[os] invalid quantum '%s': it must be a positive number\n", arg2);
                return 0;
            }
            sched_set_policy(SCHED_RR, q);
            printf("[os] scheduler set to Round Robin, quantum %d instructions\n", q);
        } else {
            printf("[os] usage: sched fcfs OR sched rr <quantum>\n");
        }
        return 0;
    }

    /* Command: set <name> <value> */
    if (strcmp(cmd, "set") == 0) {
        int val = atoi(arg2);
        if (tokens < 3 || val < 0) {
            printf("[os] usage: set <switch_proc|switch_thread|io_time> <value of 0 or more>\n");
            return 0;
        }
        if (strcmp(arg1, "switch_proc") == 0 || strcmp(arg1, "overhead_proc") == 0) {
            sched_set_switch_proc_cost(val);
            printf("[os] process switch overhead set to %d cycles\n", val);
        } else if (strcmp(arg1, "switch_thread") == 0 || strcmp(arg1, "overhead_thread") == 0) {
            sched_set_switch_thread_cost(val);
            printf("[os] thread switch overhead set to %d cycles\n", val);
        } else if (strcmp(arg1, "io_time") == 0 || strcmp(arg1, "iotime") == 0) {
            os_set_io_cycles(val);
            printf("[os] I/O device time set to %d cycles\n", val);
        } else {
            printf("[os] unknown parameter '%s'. (Options: switch_proc, switch_thread, io_time)\n", arg1);
        }
        return 0;
    }

    /* Command: stats */
    if (strcmp(cmd, "stats") == 0) {
        sched_print_stats();
        return 0;
    }

    /* Command: trace on/off */
    if (strcmp(cmd, "trace") == 0) {
        if (strcmp(arg1, "on") == 0) {
            hw_set_trace(1);
            printf("[os] tracing ON\n");
        } else if (strcmp(arg1, "off") == 0) {
            hw_set_trace(0);
            printf("[os] tracing OFF\n");
        } else {
            printf("[os] usage: trace on|off\n");
        }
        return 0;
    }

    /* Command: log on/off */
    if (strcmp(cmd, "log") == 0) {
        if (strcmp(arg1, "on") == 0) {
            proc_set_log(1);
            printf("[os] transition logging ON\n");
        } else if (strcmp(arg1, "off") == 0) {
            proc_set_log(0);
            printf("[os] transition logging OFF\n");
        } else {
            printf("[os] usage: log on|off\n");
        }
        return 0;
    }

    /* Command: quit / exit */
    if (strcmp(cmd, "quit") == 0 || strcmp(cmd, "exit") == 0) {
        return 1;
    }

    printf("[os] unknown command '%s'. (Commands: run, at, ps, go, step, sched, set, stats, trace, log, quit)\n", cmd);
    return 0;
}

/* Purpose: Run the commands in a script file
Signature:const char* -> void */
void shell_run_file(const char *filename)
{
    FILE *f = fopen(filename, "r");
    if (!f) {
        printf("[os] error: cannot open script file '%s'\n", filename);
        return;
    }

    char line[256];
    while (fgets(line, sizeof(line), f)) {
        printf("vm16> %s", line);
        if (strchr(line, '\n') == NULL) printf("\n");
        if (shell_execute_line(line))
            break;
    }
    fclose(f);
}

/* Purpose: Read and run commands from the keyboard
Signature:void -> void */
void shell_interactive(void)
{
    char line[256];
    while (1) {
        printf("vm16> ");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin))
            break;
        if (shell_execute_line(line))
            break;
    }
}

