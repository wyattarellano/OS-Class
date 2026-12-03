#ifndef OS_H
#define OS_H

#include "vm16.h"

void os_init(void);
void os_set_io_cycles(int cycles);
int os_get_io_cycles(void);
void os_check_sleeping_threads(void);
void os_io_cancel(int tid);
long os_get_timer_count(void);
long os_get_syscall_count(void);
long os_get_fault_count(void);

#endif /* OS_H */

