#ifndef __MACH_ESP32P4_CLOCK_H__
#define __MACH_ESP32P4_CLOCK_H__

unsigned int get_pllclk(void);
unsigned int get_sysclk_freq(void);
unsigned int get_stkclk(void);
unsigned int get_pclk2(void);
unsigned int get_pclk1(void);
unsigned int get_hclk(void);
unsigned int get_adclk(void);
void clock_init(void);

#endif
