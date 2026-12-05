#include <kernel/systick.h>
#include <foundation.h>
#include <asm/sysclk.h>
#include <asm/mach/esp32p4.h>

/*
 * Measured on hardware: mtime advances at 320 MHz.  Xinu's esp32p4.h still
 * carries P4_TIMER_FREQ = 400 MHz (a known 9/8 timing bug there), so do not
 * use that value for the tick.
 */
#define YAOS_P4_TIMER_FREQ  320000000UL
#define TICK_CYCLES         (YAOS_P4_TIMER_FREQ / HZ)

static unsigned int sysclk_period;

extern void trap_handler(void);

#define P4_CLIC_INT(i) ((volatile unsigned char *)(P4_CLIC_BASE + 0x1000UL + (i)*4))
#define P4_NIRQ P4_CLIC_NIRQ

typedef void (*irq_handler_t)(void);
static irq_handler_t const mtvt_table[P4_NIRQ]
	__attribute__((section(".rodata.vtable"), aligned(64), used)) = {
	[0 ... P4_NIRQ - 1] = trap_handler,
};

int sysclk_init(void)
{
	unsigned int mtvec = (unsigned int)trap_handler | 3; /* CLIC mode */
	unsigned int mtvt  = (unsigned int)mtvt_table;
	__asm__ __volatile__("csrw mtvec, %0" :: "r"(mtvec) : "memory");
	/* csrw mtvt, mtvt (CSR 0x307) */
	__asm__ __volatile__("csrw 0x307, %0" :: "r"(mtvt) : "memory");

	*(volatile unsigned int *)(P4_CLIC_BASE + 0x8) = 0; /* mintthresh */
	/* Enable CLIC timer line 7, vectored via mtvt */
	volatile unsigned char *clic7 = P4_CLIC_INT(7);
	clic7[1] = 1;   /* ie */
	clic7[2] = 1;   /* attr: SHV=1, vectored */
	clic7[3] = 128; /* ctl: priority */
	clic7[0] = 0;   /* ip clear */

	sysfreq = HZ;
	sysclk_period = TICK_CYCLES;
	mtimecmp_write(mtime_read() + TICK_CYCLES);
	return NVECTOR_SYSTICK;
}

unsigned int get_sysclk_period(void) { return sysclk_period; }
