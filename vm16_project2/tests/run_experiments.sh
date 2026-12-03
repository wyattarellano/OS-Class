#!/bin/bash
# Runs Experiments D, G and H and saves the output in tests/experiments.
# Usage (from the project folder):  make && bash tests/run_experiments.sh

cd "$(dirname "$0")/.." || exit 1
E=tests/experiments
mkdir -p "$E"
rm -f "$E"/*
TABLE="$E/experiment_D_table.txt"

# Purpose: To run the script read from standard input and save it and its output
experiment() {
    cat > "$E/$1.script.txt"
    timeout 60 ./vm16 -f "$E/$1.script.txt" > "$E/$1.output.txt" 2>&1
}

# Purpose: To print one value from a stats report, given the text before it
value() { sed -n "s/^$2 *\([0-9.]*\).*/\1/p" "$E/$1.output.txt" | head -1; }

printf '%-8s %-9s %7s %10s %9s %9s %7s %9s %9s %9s %11s\n' \
    policy overhead cycles user idle cpu% switches avg_turn avg_wait avg_resp throughput > "$TABLE"

for overhead in default zero; do
    for policy in fcfs rr2 rr5 rr10; do
        name="D_${policy}_${overhead}"
        {
            echo 'log off'
            case "$policy" in
                fcfs) echo 'sched fcfs' ;;
                *)    echo "sched rr ${policy#rr}" ;;
            esac
            if [ "$overhead" = zero ]; then
                echo 'set switch_proc 0'
                echo 'set switch_thread 0'
            fi
            printf 'run burst 30\nrun burst 12\nrun burst 20\nat 5 run burst 8\ngo\nstats\nquit\n'
        } | experiment "$name"
        cycles=$(value "$name" 'Total simulated cycles:')
        user=$(value "$name" 'User instructions:')
        idle=$(value "$name" 'Idle cycles:')
        switches=$(value "$name" 'Process switches:')
        turn=$(value "$name" 'Average Turnaround Time:')
        wait=$(value "$name" 'Average Waiting Time:')
        resp=$(value "$name" 'Average Response Time:')
        thru=$(value "$name" 'Throughput:')
        util=$(awk -v u="$user" -v c="$cycles" 'BEGIN { printf "%.1f", 100 * u / c }')
        printf '%-8s %-9s %7s %10s %9s %9s %7s %9s %9s %9s %11s\n' \
            "$policy" "$overhead" "$cycles" "$user" "$idle" "$util" "$switches" "$turn" "$wait" "$resp" "$thru" >> "$TABLE"
    done
done

# Experiment H: one CPU-bound and two I/O-bound processes, then all CPU-bound
for policy in 'fcfs' 'rr 5'; do
    tag=${policy// /}
    printf 'sched %s\nrun longloop\nrun iobound\nrun iobound\ngo\nstats\nquit\n' "$policy" | experiment "H_mixed_$tag"
    printf 'log off\nsched %s\nrun burst 186\nrun burst 186\nrun burst 186\ngo\nstats\nquit\n' "$policy" | experiment "H_cpu_only_$tag"
done

# Experiment G: the same workers as processes and as threads, with and without a failure
for program in forkwork threadwork forkwork_fail threadwork_fail; do
    printf 'sched rr 5\nrun %s\ngo\nstats\nquit\n' "$program" | experiment "G_$program"
done

cat "$TABLE"
