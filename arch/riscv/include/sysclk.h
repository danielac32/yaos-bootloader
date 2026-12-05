#ifndef __RISCV_SYSCLK_H__
#define __RISCV_SYSCLK_H__

#include <types.h>

#define SYSTICK_INT		7 /* M-mode timer */
#define SYSTICK_FLAG()		0
#define SYSTICK_MAX		0xFFFFFFFFU

#define P4_CLINT_BASE		0x20000000UL
#define P4_MTIMECMP_LO		(*(volatile uint32_t *)(P4_CLINT_BASE + 0x4000UL))
#define P4_MTIMECMP_HI		(*(volatile uint32_t *)(P4_CLINT_BASE + 0x4004UL))
#define P4_MTIME_LO		(*(volatile uint32_t *)(P4_CLINT_BASE + 0xBFF8UL))
#define P4_MTIME_HI		(*(volatile uint32_t *)(P4_CLINT_BASE + 0xBFFCUL))

static inline uint64_t mtime_read(void)
{
	uint32_t hi, lo;
	do { hi = P4_MTIME_HI; lo = P4_MTIME_LO; } while (hi != P4_MTIME_HI);
	return ((uint64_t)hi << 32) | lo;
}

static inline void mtimecmp_write(uint64_t when)
{
	P4_MTIMECMP_HI = 0xFFFFFFFFU;
	P4_MTIMECMP_LO = (uint32_t)when;
	P4_MTIMECMP_HI = (uint32_t)(when >> 32);
}

#define reset_sysclk()		mtimecmp_write(mtime_read() + 1000000ULL)
#define set_sysclk(v)
#define stop_sysclk()		__asm__ __volatile__("csrc mie, %0" :: "r"(1UL << 7) : "memory")
#define run_sysclk()		__asm__ __volatile__("csrs mie, %0" :: "r"(1UL << 7) : "memory")

static inline unsigned int get_sysclk(void) { return (unsigned int)mtime_read(); }
static inline unsigned int get_sysclk_max(void) { return 0xFFFFFFFFU; }
static inline unsigned int get_raw_sysclk_max(void) { return SYSTICK_MAX; }

#define ticks_to_clks(ticks)	(ticks)
#define set_sleep_interval(clks)
#define run_sysclk_periodic()

int sysclk_init(void);
unsigned int get_sysclk_period(void);

#include <asm/mach/clock.h>

#define KHZ			1000U
#define MHZ			1000000U

#endif /* __RISCV_SYSCLK_H__ */
