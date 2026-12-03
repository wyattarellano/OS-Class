#!/bin/bash
# Runs tests T1-T14. Each script is saved in tests/scripts and each actual
# output in tests/results, so every result can be inspected and repeated.
# Usage (from the project folder):  make && bash tests/run_tests.sh

cd "$(dirname "$0")/.." || exit 1
S=tests/scripts
R=tests/results
mkdir -p "$S" "$R"
rm -f "$R"/*
SUMMARY="$R/SUMMARY.txt"
pass=0
fail=0

# Purpose: To save the script read from standard input as tests/scripts/<id>.txt
script() { cat > "$S/$1.txt"; }

# Purpose: To record one test's result in the summary
report() {
    if [ "$3" = 0 ]; then
        pass=$((pass + 1)); echo "PASS  $1  $2" | tee -a "$SUMMARY"
    else
        fail=$((fail + 1)); echo "FAIL  $1  $2" | tee -a "$SUMMARY"
    fi
}

# Purpose: To run a saved script and check its output against regular expressions
check() {
    local id="$1" objective="$2" bad=0 pattern
    shift 2
    timeout 30 ./vm16 -f "$S/$id.txt" > "$R/$id.txt" 2>&1 || bad=1
    for pattern in "$@"; do
        grep -Eq -- "$pattern" "$R/$id.txt" || { bad=1; echo "      missing: $pattern" | tee -a "$SUMMARY"; }
    done
    grep -q 'os panic\|os warning\|go stopped' "$R/$id.txt" && { bad=1; echo "      invariant or hang message" | tee -a "$SUMMARY"; }
    report "$id" "$objective" "$bad"
}

# Purpose: To run one program in single-program mode and check its output
single() {
    local id="$1" program="$2" pattern="$3" bad=0
    timeout 30 ./vm16 "$program" > "$R/$id.txt" 2>&1 || bad=1
    grep -Eq -- "$pattern" "$R/$id.txt" || bad=1
    grep -q 'vm16>' "$R/$id.txt" && bad=1
    report "$id" "single-program mode: $program" "$bad"
}

# ---- T1: Project 1 regression ----
single T1a countdown '^5 4 3 2 1 *$'
single T1b sum '^55 *$'
single T1c fib '^0 1 1 2 3 5 8 13 21 34 *$'
single T1d longloop '^100 *$'
single T1e illegal_output 'ILLEGAL'
single T1f illegal_memory 'MEMFAULT.*0x100'
single T1g illegal_opcode 'ILLEGAL'
grep -q '33 instructions, 1 timer interrupt, 7 system calls' "$R/T1a.txt"
report T1h "countdown keeps its Project 1 counts" $?
timeout 30 ./vm16 countdown --trace > "$R/T1i.txt" 2>&1
grep -q 'P1.T1 PC=0x000 IR=0x5005' "$R/T1i.txt"
report T1i "trace shows the process and thread ID" $?

script T1j <<'E'
log off
sched fcfs
run countdown
run sum
run fib
run longloop
run illegal_output
run illegal_memory
go
stats
quit
E
check T1j "all Project 1 programs together" '^5 4 3 2 1 *$' '^55 *$' '^0 1 1 2 3 5 8 13 21 34 *$' '^100 *$' 'ILLEGAL' 'MEMFAULT'

# ---- T2: multiple processes ----
script T2 <<'E'
log off
run countdown
run sum
run fib
run longloop
step 10
ps
go
quit
E
check T2 "four processes have separate PCBs and TCBs" '^1 +0 +[A-Z]+ +1 ' '^2 +0 +[A-Z]+ +2 ' '^3 +0 +[A-Z]+ +3 ' '^4 +0 +[A-Z]+ +4 ' '^4 +4 +[A-Z]+ +0x'

# ---- T3: state transitions ----
script T3 <<'E'
sched rr 2
run iobound
run burst 12
go
quit
E
check T3 "every state transition is logged" 'NEW -> READY' 'READY -> RUNNING' 'RUNNING -> READY +\(quantum expired\)' 'RUNNING -> BLOCKED +\(I/O request\)' 'BLOCKED -> READY +\(I/O completed\)' 'RUNNING -> EXIT'

# ---- T4: timer-driven context switching ----
script T4 <<'E'
sched rr 5
set switch_proc 2
run burst 12
run burst 12
go
stats
quit
E
check T4 "the timer preempts after exactly Q instructions" '\[t=5\] P1.T1 RUNNING -> READY +\(quantum expired\)' '\[t=7\] P2.T2 READY -> RUNNING +\(2 cycles switch overhead\)' '\[t=12\] P2.T2 RUNNING -> READY' 'Process switches: +5'

# ---- T5: register preservation ----
script T5 <<'E'
log off
sched rr 2
run acc_up
run acc_down
go
stats
quit
E
check T5 "AC survives switches every 2 instructions" '^350 *$' '^550 *$'

# ---- T6, T7: scheduling agrees with the hand calculation ----
script T6 <<'E'
log off
sched fcfs
run burst 30
run burst 12
run burst 20
at 5 run burst 8
go
stats
quit
E
check T6 "FCFS agrees with the hand calculation" \
    'Total simulated cycles: 76$' 'Process switches: +3$' \
    '^1 +burst_30 +[0-9]+ +0 +0 +30 +30 +0 +30 +0 *$' \
    '^2 +burst_12 +[0-9]+ +0 +32 +44 +12 +32 +44 +32 *$' \
    '^3 +burst_20 +[0-9]+ +0 +46 +66 +20 +46 +66 +46 *$' \
    '^4 +burst_8 +[0-9]+ +5 +68 +76 +8 +63 +71 +63 *$'

script T7 <<'E'
log off
sched rr 5
run burst 30
run burst 12
run burst 20
at 5 run burst 8
go
stats
quit
E
check T7 "RR(5) agrees with the hand calculation" \
    'Total simulated cycles: 96$' 'Process switches: +13$' \
    '^1 +burst_30 +[0-9]+ +0 +0 +96 +30 +66 +96 +0 *$' \
    '^2 +burst_12 +[0-9]+ +0 +7 +63 +12 +51 +63 +7 *$' \
    '^3 +burst_20 +[0-9]+ +0 +14 +84 +20 +64 +84 +14 *$' \
    '^4 +burst_8 +[0-9]+ +5 +28 +59 +8 +46 +54 +23 *$'

# ---- T8: parent and child processes ----
script T8a <<'E'
log off
run forkdemo
go
run waitdemo
go
quit
E
check T8a "FORK, WAIT, exit status, and a second WAIT" '^7 42 *$' '^42 -1 *$'

script T8b <<'E'
log off
sched rr 5
run zombie
step 20
ps
go
ps
quit
E
check T8b "a child exiting before WAIT stays a zombie until collected" '^2 +1 +EXIT +0 ' '^5 *$'

script T8c <<'E'
log off
sched rr 5
run orphan
step 12
ps
go
quit
E
check T8c "an orphan keeps running with parent 0" '^2 +0 +(READY|RUNNING) ' '^8 *$'

script T8d <<'E'
log off
sched fcfs
run forkfull
go
ps
run countdown
go
quit
E
check T8d "FORK returns -1 when the process table is full" '^-1 *$' '^5 4 3 2 1 *$'

# ---- T9: memory isolation ----
script T9 <<'E'
log off
run peek_next
run sum
go
stats
quit
E
check T9 "a process cannot read the next partition" 'MEMFAULT: P1.T1 .*0x100' '^55 *$'

# ---- T10, T11: threads ----
script T10 <<'E'
log off
run threaddemo
step 12
ps
go
quit
E
check T10 "one process runs three threads" '^1 +1 +[A-Z]+ +0x' '^2 +1 +[A-Z]+ +0x' '^3 +1 +[A-Z]+ +0x' '^777 *$' '^200 *$'

script T11 <<'E'
run threaddemo
go
quit
E
check T11 "threads share memory and run while one is blocked" '^200 *$' 'P1.T3 RUNNING -> BLOCKED'
awk '/P1.T3 RUNNING -> BLOCKED/{w=1} /P1.T3 BLOCKED -> READY/{w=0} w&&/P1.T1 READY -> RUNNING/{a=1} w&&/P1.T2 READY -> RUNNING/{b=1} END{exit !(a&&b)}' "$R/T11.txt"
report T11b "T1 and T2 run while T3 is blocked" $?

# ---- T12: blocking and I/O ----
script T12a <<'E'
sched rr 5
run longloop
run iobound
run iobound
go
stats
quit
E
check T12a "the CPU keeps working during I/O" 'I/O completed' '^100 *$' 'Idle cycles: +0 '

script T12b <<'E'
log off
run sleeper
go
at 200 run countdown
go
stats
quit
E
check T12b "the CPU idles and wakes for SLEEP and late arrivals" '^3 *$' '^5 4 3 2 1 *$' 'Idle cycles: +[1-9]'

# ---- T13: faults do not stop the system ----
script T13 <<'E'
log off
run illegal_output
run illegal_memory
run illegal_opcode
run fib
go
stats
quit
E
check T13 "faulting processes end and the others continue" 'ILLEGAL' 'MEMFAULT' '^0 1 1 2 3 5 8 13 21 34 *$' ' -1 +[0-9]+ +[0-9]+'

# ---- T14: cleanup ----
script T14a <<'E'
log off
E
for i in $(seq 1 40); do printf 'run burst 5\ngo\n' >> "$S/T14a.txt"; done
printf 'ps\nquit\n' >> "$S/T14a.txt"
check T14a "PCBs and partitions are reused across 40 processes" 'P40 created'
grep -q 'error' "$R/T14a.txt"; [ $? = 1 ]
report T14b "no table-full errors across 40 processes" $?

script T14c <<'E'
log off
E
for i in $(seq 1 16); do echo 'run burst 5' >> "$S/T14c.txt"; done
printf 'go\nrun countdown\ngo\nquit\n' >> "$S/T14c.txt"
check T14c "the 16th process is refused, then space is reused" 'no free memory partition' '^5 4 3 2 1 *$'

# ---- Scripts always produce the same output ----
for id in T7 T11 T12a; do
    timeout 30 ./vm16 -f "$S/$id.txt" 2>&1 | cmp -s - "$R/$id.txt"
    report "R-$id" "the same script gives the same output" $?
done

echo "----" | tee -a "$SUMMARY"
echo "$pass passed, $fail failed" | tee -a "$SUMMARY"
[ "$fail" = 0 ]
