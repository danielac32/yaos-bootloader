#include <asm/mach/clock.h>
#include <types.h>

unsigned int get_pllclk(void)     { return 400000000; }
unsigned int get_sysclk_freq(void){ return 400000000; }
unsigned int get_stkclk(void)     { return 400000000; }
unsigned int get_pclk2(void)      { return 100000000; }
unsigned int get_pclk1(void)      { return 100000000; }
unsigned int get_hclk(void)       { return 200000000; }
unsigned int get_adclk(void)      { return 20000000;  }
void clock_init(void) {}
