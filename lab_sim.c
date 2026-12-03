#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
#include <time.h>
#include <pthread.h>
#include <semaphore.h>

#define NUM_CHILDREN 4
#define JOBS_PER_CHILD 3
#define NUM_JOBS (NUM_CHILDREN * JOBS_PER_CHILD)
#define NUM_THREADS 3
#define WORK 100000

#define HIGH 1
#define MEDIUM 2
#define LOW 3

int use_mutex = 0;

int simulate_failure = 0;

int completed_work = 0;

pthread_mutex_t counter_mutex;
sem_t database_sem;

// A Job is a structure: (job_id priority)
struct Job {
    int job_id;
    int priority;
};

// A ThreadData is a structure: (thread_id job_id)
struct ThreadData {
    int thread_id;
    int job_id;
};


// (arrayof (arrayof Job))
struct Job jobs[NUM_CHILDREN][JOBS_PER_CHILD] = {
    {{1, LOW}, {2, HIGH}, {3, MEDIUM}},
    {{4, MEDIUM}, {5, LOW}, {6, HIGH}},
    {{7, HIGH}, {8, LOW}, {9, MEDIUM}},
    {{10, LOW}, {11, MEDIUM}, {12, HIGH}}
};

// int --> string
// Purpose: To return the name of the given priority
const char *priority_name(int priority)
{

    if (priority == HIGH) return "HIGH";
    if (priority == MEDIUM) return "MEDIUM";
    return "LOW";
}

// ThreadData --> NULL
// Purpose: To process this thread's share of the job's workload units
//          and write its results to the shared database
// Effect: completed_work is incremented once for each unit processed, and
//         database_sem is decremented while writing then incremented again
void *worker(void *arg)
{
    struct ThreadData *data = (struct ThreadData *)arg;

    int start = (data->thread_id - 1) * (WORK / NUM_THREADS);
    int end = data->thread_id * (WORK / NUM_THREADS);

    if (data->thread_id == NUM_THREADS) {
        end = WORK;
    }

    for (int i = start; i < end; i++) {
        volatile long calculation = 0;
        for (int j = 0; j < 1000; j++) {
            calculation = calculation + j * i;
        }

        if (use_mutex) {
            pthread_mutex_lock(&counter_mutex);
        }

        completed_work++;

        if (use_mutex) {
            pthread_mutex_unlock(&counter_mutex);
        }
    }

    sem_wait(&database_sem);
    printf("Job %d, Thread %d writing results (units %d-%d)\n",
           data->job_id, data->thread_id, start, end - 1);
    usleep(10000);
    sem_post(&database_sem);

    printf("Job %d, Thread %d finished.\n", data->job_id, data->thread_id);

    return NULL;
}

// Job --> (void)
// Purpose: To run the given job by splitting its workload among NUM_THREADS threads
// Effect: completed_work is increased by WORK (by the worker threads)
void execute_job(struct Job job)
{
    pthread_t threads[NUM_THREADS];
    struct ThreadData data[NUM_THREADS];
    struct timespec job_start, job_end;

    clock_gettime(CLOCK_MONOTONIC, &job_start);

    printf("\nStarting Job %d (Priority %s)\n",
           job.job_id, priority_name(job.priority));

    for (int i = 0; i < NUM_THREADS; i++) {
        data[i].thread_id = i + 1;
        data[i].job_id = job.job_id;

        pthread_create(&threads[i], NULL, worker, &data[i]);
    }

    for (int i = 0; i < NUM_THREADS; i++) {
        pthread_join(threads[i], NULL);
    }

    clock_gettime(CLOCK_MONOTONIC, &job_end);

    double job_elapsed = (job_end.tv_sec - job_start.tv_sec) +
                         (job_end.tv_nsec - job_start.tv_nsec) / 1000000000.0;

    printf("Job %d completed in %.4f seconds.\n", job.job_id, job_elapsed);
}

// (arrayof Job) --> (void)
// Purpose: To sort the given jobs in HIGH, MEDIUM, LOW priority order
// Effect: The jobs in list are rearranged in place
void sort_by_priority(struct Job list[])
{
    for (int i = 0; i < JOBS_PER_CHILD - 1; i++) {
        for (int j = 0; j < JOBS_PER_CHILD - 1 - i; j++) {
            if (list[j].priority > list[j + 1].priority) {
                struct Job temp = list[j];
                list[j] = list[j + 1];
                list[j + 1] = temp;
            }
        }
    }

}

// int int --> (void)
// Purpose: To run the given child's jobs in priority order and report each
//          finished job to the parent through the given pipe
// Effect: completed_work is set to 0 and jobs[child_number] is sorted into priority order
void child_process(int child_number, int report_pipe)
{
    struct timespec child_start, child_end;

    clock_gettime(CLOCK_MONOTONIC, &child_start);

    printf("\nChild %d: PID = %d, PPID = %d\n",
           child_number + 1, getpid(), getppid());

    printf("Child %d assigned jobs: %d, %d, %d\n",
           child_number + 1,
           jobs[child_number][0].job_id,
           jobs[child_number][1].job_id,
           jobs[child_number][2].job_id);

    sort_by_priority(jobs[child_number]);

    completed_work = 0;

    pthread_mutex_init(&counter_mutex, NULL);
    sem_init(&database_sem, 0, 2);

    for (int i = 0; i < JOBS_PER_CHILD; i++) {

        execute_job(jobs[child_number][i]);

        write(report_pipe, &jobs[child_number][i].job_id, sizeof(int));

        if (simulate_failure && child_number == 1 && i == 0) {

            printf("\nChild %d is simulating a failure!\n",
                   child_number + 1);

            exit(1);
        }
    }

    printf("\nChild %d completed all jobs.\n", child_number + 1);

    printf("Child %d completed workload count: %d (expected %d)\n",
           child_number + 1, completed_work, JOBS_PER_CHILD * WORK);

    clock_gettime(CLOCK_MONOTONIC, &child_end);

    double child_elapsed = (child_end.tv_sec - child_start.tv_sec) +
                           (child_end.tv_nsec - child_start.tv_nsec) / 1000000000.0;

    printf("Child %d execution time: %.4f seconds\n", child_number + 1,
           child_elapsed);

    pthread_mutex_destroy(&counter_mutex);
    sem_destroy(&database_sem);

    close(report_pipe);
    exit(0);
}

// int (arrayof string) --> int
// Purpose: To create the child processes, wait for them to finish, and
//          report any jobs that were not completed
// Effect: use_mutex and simulate_failure are set from the command-line argument
int main(int argc, char *argv[])
{
    int report_pipe[2];

    if (argc > 1 && argv[1][0] == 's') {
        use_mutex = 1;
    }

    if (argc > 1 && argv[1][0] == 'f') {
        use_mutex = 1;
        simulate_failure = 1;
    }

    pipe(report_pipe);

    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);

    for (int i = 0; i < NUM_CHILDREN; i++) {
        pid_t pid = fork();

        if (pid == 0) {
            close(report_pipe[0]);
            child_process(i, report_pipe[1]);
        }
    }

    close(report_pipe[1]);

    int status;

    for (int i = 0; i < NUM_CHILDREN; i++) {
        pid_t finished_pid = waitpid(-1, &status, 0);

        if (finished_pid > 0) {
            if (WIFEXITED(status)) {
                printf("\nParent: Child PID %d exited with status %d\n",
                       finished_pid, WEXITSTATUS(status));

                if (WEXITSTATUS(status) != 0) {
                    printf("Parent: Child PID %d terminated abnormally "
                           "(simulated failure).\n", finished_pid);
                }
            }
            else if (WIFSIGNALED(status)) {
                printf("\nParent: Child PID %d was terminated by signal %d "
                       "(abnormal termination)\n",
                       finished_pid, WTERMSIG(status));
            }
        }
    }

    int finished[NUM_JOBS + 1] = {0};
    int job_id;
    int finished_count = 0;

    while (read(report_pipe[0], &job_id, sizeof(int)) == sizeof(int)) {
        finished[job_id] = 1;
        finished_count++;
    }

    close(report_pipe[0]);

    printf("\nParent: %d of %d jobs finished.\n", finished_count, NUM_JOBS);

    for (int j = 1; j <= NUM_JOBS; j++) {
        if (!finished[j]) {
            printf("Parent detected unfinished job: %d\n", j);
        }
    }

    clock_gettime(CLOCK_MONOTONIC, &end);
    double elapsed = (end.tv_sec - start.tv_sec) +
                     (end.tv_nsec - start.tv_nsec) / 1000000000.0;

    printf("\nTotal elapsed time: %.4f seconds\n", elapsed);

    return 0;
}
