#include <stdio.h>
#include <string.h>
#include "vm16.h"
#include "hw.h"

static int memory[MEM_SIZE];

/* CPU registers */
static int PC;
static int IR;
static int AC;
static int MODE;
static int IE;
static int BASE;
static int LIMIT;

/* Machine state */
static int halted;
static int idle;
static int pending[NUM_INTS];
static int fault_address;
static int fault_pc;
static int current_pc;

/* Programmable timer */
static int timer_target;
static int timer_counter;

/* Simulated I/O device */
static int io_active;
static int io_remaining;

/* Counters and clock */
static long clock_cycles;
static long user_instructions;
static long idle_cycles;
static long overhead_cycles;

static int trace_enabled;
static int trace_tag_a;
static int trace_tag_b;

/* Purpose: Convert a 16-bit word to a signed number
Signature:int -> int */
static int to_signed(int value)
{
    value = value & 0xFFFF;
    if (value >= 0x8000)
        value = value - 0x10000;
    return value;
}

/* Purpose: Mark an interrupt as pending
Signature:int -> void */
static void raise_interrupt(int type)
{
    if (type >= 0 && type < NUM_INTS)
        pending[type] = 1;
}

/* Purpose: Reset memory, registers, timer, I/O device and counters
Signature:void -> void */
void hw_init(void)
{
    memset(memory, 0, sizeof(memory));
    memset(pending, 0, sizeof(pending));
    PC = 0;
    IR = 0;
    AC = 0;
    MODE = KERNEL_MODE;
    IE = 1;
    BASE = 0;
    LIMIT = OS_LIMIT;
    halted = 0;
    idle = 0;
    fault_address = 0;
    fault_pc = 0;
    current_pc = 0;
    timer_target = 20;
    timer_counter = 0;
    io_active = 0;
    io_remaining = 0;
    clock_cycles = 0;
    user_instructions = 0;
    idle_cycles = 0;
    overhead_cycles = 0;
    trace_enabled = 0;
    trace_tag_a = 0;
    trace_tag_b = 0;
}

/* Purpose: Set the BASE and LIMIT registers
Signature:int int -> void */
void hw_set_relocation(int base, int limit)
{
    BASE = base;
    LIMIT = limit;
}

/* Purpose: Load the timer with n and clear any old timer interrupt
Signature:int -> void */
void hw_timer_set(int n)
{
    timer_target = n;
    timer_counter = 0;
    pending[INT_TIMER] = 0;   /* an old expiry must not hit the next thread */
}

/* Purpose: Turn CPU idling on or off
Signature:int -> void */
void hw_set_idle(int on)
{
    idle = on;
}

/* Purpose: Return 1 if the CPU is idle
Signature:void -> int */
int hw_is_idle(void)
{
    return idle;
}

/* Purpose: Return 1 if the machine has halted
Signature:void -> int */
int hw_is_halted(void)
{
    return halted;
}

/* Purpose: Set whether the machine is halted
Signature:int -> void */
void hw_set_halted(int h)
{
    halted = h;
}

/* Purpose: Return 1 if the I/O device is busy
Signature:void -> int */
int hw_is_io_active(void)
{
    return io_active;
}

/* Purpose: Start an I/O operation that lasts the given number of cycles
Signature:int -> void */
void hw_io_start(int cycles)
{
    io_active = 1;
    io_remaining = cycles;
}

/* Purpose: Return the simulated time in cycles
Signature:void -> long */
long hw_clock(void)
{
    return clock_cycles;
}

/* Purpose: Return the BASE register
Signature:void -> int */
int hw_get_base(void)
{
    return BASE;
}

/* Purpose: Return the LIMIT register
Signature:void -> int */
int hw_get_limit(void)
{
    return LIMIT;
}

/* Purpose: Turn instruction tracing on or off
Signature:int -> void */
void hw_set_trace(int on)
{
    trace_enabled = on;
}

/* Purpose: Return 1 if instruction tracing is on
Signature:void -> int */
int hw_get_trace(void)
{
    return trace_enabled;
}

/* Purpose: Set the two numbers printed on each trace line
Signature:int int -> void */
void hw_set_trace_tag(int a, int b)
{
    trace_tag_a = a;
    trace_tag_b = b;
}

/* Purpose: Return the number of user instructions executed
Signature:void -> long */
long hw_get_user_instructions(void)
{
    return user_instructions;
}

/* Purpose: Return the number of idle cycles
Signature:void -> long */
long hw_get_idle_cycles(void)
{
    return idle_cycles;
}

/* Purpose: Return the number of kernel overhead cycles
Signature:void -> long */
long hw_get_overhead_cycles(void)
{
    return overhead_cycles;
}

/* Purpose: Charge kernel overhead cycles and advance the clock and I/O device
Signature:int -> void */
void hw_overhead(int cycles)
{
    overhead_cycles += cycles;
    clock_cycles += cycles;
    if (io_active) {
        io_remaining -= cycles;
        if (io_remaining <= 0) {
            io_active = 0;
            io_remaining = 0;
            raise_interrupt(INT_IO);
        }
    }
}

/* Purpose: Read a word from a physical address
Signature:int -> int */
int hw_mem_read_physical(int address)
{
    if (address >= 0 && address < MEM_SIZE)
        return memory[address];
    return 0;
}

/* Purpose: Write a word to a physical address
Signature:int int -> void */
void hw_mem_write_physical(int address, int value)
{
    if (address >= 0 && address < MEM_SIZE)
        memory[address] = value & 0xFFFF;
}

/* Purpose: Convert a logical address to physical, raising MEMFAULT if it is invalid
Signature:int int* -> int */
static int translate_address(int logical, int *physical)
{
    if (MODE == KERNEL_MODE) {
        if (logical < 0 || logical >= MEM_SIZE) {
            fault_address = logical;
            fault_pc = current_pc;
            raise_interrupt(INT_MEMFAULT);
            return 0;
        }
        *physical = logical;
        return 1;
    }

    /* USER_MODE */
    if (logical < 0 || logical >= LIMIT) {
        fault_address = logical;
        fault_pc = current_pc;
        raise_interrupt(INT_MEMFAULT);
        return 0;
    }
    *physical = BASE + logical;
    return 1;
}

/* Purpose: Read from memory user
Signature:int int* -> int */
static int mem_read_user(int logical, int *value)
{
    int phys = 0;
    if (!translate_address(logical, &phys))
        return 0;
    *value = memory[phys];
    return 1;
}

/* Purpose: Write to memory user
Signature:int int -> int */
static int mem_write_user(int logical, int value)
{
    int phys = 0;
    if (!translate_address(logical, &phys))
        return 0;
    memory[phys] = value & 0xFFFF;
    return 1;
}

/* Purpose: Print the instruction just executed
Signature:void -> void */
static void print_trace_line(void)
{
    const char *names[] = {
        "HALT", "LOAD", "STORE", "ADD", "SUB",
        "LOADI", "JUMP", "JZ", "JNEG", "SYSCALL", "OUT"
    };
    int opcode = (IR >> 12) & 0xF;
    int operand = IR & 0xFFF;
    const char *name = (opcode <= 10) ? names[opcode] : "???";

    printf("  P%d.T%d PC=0x%03X IR=0x%04X (%-7s 0x%03X) AC=%d\n",
           trace_tag_a, trace_tag_b, current_pc, IR, name, operand, AC);
}

/* Purpose: Decode the instruction in IR and carry it out
Signature:void -> void */
static void execute_instruction(void)
{
    int opcode = (IR >> 12) & 0xF;
    int operand = IR & 0xFFF;
    int val = 0;

    switch (opcode) {
        case LOADI:
            AC = operand;
            break;
        case LOAD:
            if (mem_read_user(operand, &val))
                AC = to_signed(val);
            break;
        case STORE:
            mem_write_user(operand, AC);
            break;
        case ADD:
            if (mem_read_user(operand, &val))
                AC = to_signed(AC + val);
            break;
        case SUB:
            if (mem_read_user(operand, &val))
                AC = to_signed(AC - val);
            break;
        case JUMP:
            PC = operand;
            break;
        case JZ:
            if (AC == 0)
                PC = operand;
            break;
        case JNEG:
            if (AC < 0)
                PC = operand;
            break;
        case SYSCALL:
            /* Service number passed in instruction operand, arg in AC */
            raise_interrupt(INT_SYSCALL);
            break;
        case HALT:
            if (MODE == KERNEL_MODE) {
                halted = 1;
            } else {
                fault_pc = current_pc;
                raise_interrupt(INT_ILLEGAL);
            }
            break;
        case OUT:
            if (MODE == KERNEL_MODE) {
                printf("%d\n", AC);
            } else {
                fault_pc = current_pc;
                raise_interrupt(INT_ILLEGAL);
            }
            break;
        default:
            fault_pc = current_pc;
            raise_interrupt(INT_ILLEGAL);
            break;
    }
}

/* Purpose: Save the CPU state in a frame, call the OS, and restore the frame
Signature:int -> void */
static void dispatch_interrupt(int type)
{
    struct cpu_context frame;
    frame.PC = PC;
    frame.AC = AC;
    frame.MODE = MODE;
    frame.IE = IE;

    MODE = KERNEL_MODE;
    IE = 0;

    os_handle_interrupt(type, &frame);

    if (!halted) {
        PC = frame.PC;
        AC = frame.AC;
        MODE = frame.MODE;
        IE = frame.IE;
    }
}

/* Purpose: Count one cycle and raise TIMER when the timer expires
Signature:void -> void */
static void timer_tick(void)
{
    if (timer_target > 0) {
        timer_counter++;
        if (timer_counter >= timer_target) {
            timer_counter = 0;
            raise_interrupt(INT_TIMER);
        }
    }
}

/* Purpose: Handle every pending interrupt that is allowed to run
Signature:void -> void */
static void check_interrupts(void)
{
    int type;
    for (type = 0; type < NUM_INTS; type++) {
        if (halted)
            return;
        if (pending[type]) {
            if ((type == INT_TIMER || type == INT_IO) && IE == 0)
                continue;
            pending[type] = 0;
            dispatch_interrupt(type);
        }
    }
}

/* Purpose: Run one cycle: execute one instruction or idle
Signature:void -> void */
void hw_cycle(void)
{
    if (halted)
        return;

    clock_cycles++;

    /* Advance simulated I/O device */
    if (io_active) {
        io_remaining--;
        if (io_remaining <= 0) {
            io_active = 0;
            io_remaining = 0;
            raise_interrupt(INT_IO);
        }
    }

    if (idle) {
        idle_cycles++;
        timer_tick();
        check_interrupts();
        return;
    }

    /* Fetch */
    current_pc = PC;
    int phys_pc = 0;
    if (!translate_address(PC, &phys_pc)) {
        check_interrupts();
        return;
    }

    IR = memory[phys_pc];
    PC++;

    /* Execute */
    execute_instruction();
    user_instructions++;

    if (trace_enabled)
        print_trace_line();

    timer_tick();

    check_interrupts();
}

/* Purpose: Return the instruction register
Signature:void -> int */
int hw_get_ir(void) { return IR; }

/* Purpose: Return the service number of the current SYSCALL
Signature:void -> int */
int hw_get_syscall_num(void) { return IR & 0xFFF; }

/* Purpose: Return the address that caused the last MEMFAULT
Signature:void -> int */
int hw_get_fault_address(void) { return fault_address; }

/* Purpose: Return the address of the instruction that last faulted
Signature:void -> int */
int hw_get_fault_pc(void) { return fault_pc; }

/* Purpose: Copy the CPU registers into a context
Signature:struct cpu_context* -> void */
void hw_get_current_context(struct cpu_context *ctx)
{
    if (ctx) {
        ctx->PC = PC;
        ctx->AC = AC;
        ctx->MODE = MODE;
        ctx->IE = IE;
    }
}

/* Purpose: Load the CPU registers from a context
Signature:const struct cpu_context* -> void */
void hw_load_context(const struct cpu_context *ctx)
{
    if (ctx) {
        PC = ctx->PC;
        AC = ctx->AC;
        MODE = ctx->MODE;
        IE = ctx->IE;
    }
}

