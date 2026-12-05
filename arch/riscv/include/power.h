#ifndef __RISCV_POWER_H__
#define __RISCV_POWER_H__

#include <types.h>

#define __wfi()			__asm__ __volatile__("wfi" ::: "memory")
#define __wfe()			__wfi()

#define sleep_on_exit()

void __enter_sleep_mode(void);
void __enter_stop_mode(void);
void __enter_standby_mode(void);
void __sleep_on_exit(void);
void __reboot(void);

unsigned int __read_reset_source(void);

#endif /* __RISCV_POWER_H__ */
