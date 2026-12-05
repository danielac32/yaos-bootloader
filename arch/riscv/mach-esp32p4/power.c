#include <kernel/power.h>
#include <types.h>

unsigned int __read_reset_source(void) { return 1; }
void __reboot(void) { while (1) __asm__ __volatile__("wfi"); }
void __enter_sleep_mode(void) { __asm__ __volatile__("wfi"); }
void __enter_stop_mode(void)  { __asm__ __volatile__("wfi"); }
void __enter_standby_mode(void) { __asm__ __volatile__("wfi"); }
void __sleep_on_exit(void) {}
