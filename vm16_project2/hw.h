#ifndef HW_H
#define HW_H

#include "vm16.h"

void hw_init(void);
void hw_cycle(void);
void hw_set_relocation(int base, int limit);
void hw_timer_set(int n);
void hw_set_idle(int on);
void hw_overhead(int cycles);
void hw_io_start(int cycles);
long hw_clock(void);

int hw_is_idle(void);
int hw_is_halted(void);
void hw_set_halted(int h);
int hw_is_io_active(void);

int hw_mem_read_physical(int address);
void hw_mem_write_physical(int address, int value);
int hw_get_base(void);
int hw_get_limit(void);

/* Tracing and stats */
void hw_set_trace(int on);
int hw_get_trace(void);
long hw_get_user_instructions(void);
long hw_get_idle_cycles(void);
long hw_get_overhead_cycles(void);

/* The hardware prints these two numbers on each trace line; it does not
   know that the OS uses them as a process ID and a thread ID. */
void hw_set_trace_tag(int a, int b);

/* Hardware inspection functions for OS */
int hw_get_ir(void);
int hw_get_syscall_num(void);
int hw_get_fault_address(void);
int hw_get_fault_pc(void);

/* Context transfer between hardware and OS */
void hw_get_current_context(struct cpu_context *ctx);
void hw_load_context(const struct cpu_context *ctx);

/* OS Callback */
void os_handle_interrupt(int type, struct cpu_context *frame);

#endif /* HW_H */

