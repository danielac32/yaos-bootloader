#ifndef __RISCV_INTERRUPT_H__
#define __RISCV_INTERRUPT_H__

#define IRQ_MAX			128

enum {
	NVECTOR_RESET		= 1,
	NVECTOR_NMI		= 2,
	NVECTOR_HARDFAULT	= 3,
	NVECTOR_MEMMANAGE	= 4,
	NVECTOR_BUSFAULT	= 5,
	NVECTOR_USAGEFAULT	= 6,
	NVECTOR_SVC		= 11,
	NVECTOR_DEBUGMONITOR	= 12,
	NVECTOR_PENDSV		= 14,
	NVECTOR_SYSTICK		= 15,
	NVECTOR_MAX		= 16,
	NVECTOR_IRQ		= NVECTOR_MAX,
};

#define irq2vec(nirq)		((nirq) + NVECTOR_IRQ)
#define vec2irq(nvec)		((nvec) - NVECTOR_IRQ)

#define SECONDARY_IRQ_BITS	16
enum {
	PRIMARY_IRQ_MAX		= IRQ_MAX,
	SECONDARY_IRQ_MIN	= PRIMARY_IRQ_MAX,
	SECONDARY_IRQ_MAX	= (1 << (SECONDARY_IRQ_BITS - 1)),
};

#define mkvector(p, s)		((p) | (((s) + 1) << SECONDARY_IRQ_BITS))
#define get_primary_vector(x)	((x) & ((1 << SECONDARY_IRQ_BITS) - 1UL))
#define get_secondary_vector(x)	(((x) >> SECONDARY_IRQ_BITS) - 1)

#ifndef __sei
#define __sei()			__asm__ __volatile__("csrsi mstatus, 8" ::: "memory")
#define __cli()			__asm__ __volatile__("csrci mstatus, 8" ::: "memory")
#endif

#define __dmb()			__asm__ __volatile__("fence rw, rw" ::: "memory")
#define __dsb()			__asm__ __volatile__("fence rw, rw" ::: "memory")
#define __isb()			__asm__ __volatile__("fence.i" ::: "memory")

#define __irq_save(flag)						\
	do {								\
		unsigned int __m;					\
		__asm__ __volatile__("csrrci %0, mstatus, 8"		\
				     : "=r"(__m) :: "memory");		\
		(flag) = __m;						\
	} while (0)

#define __irq_restore(flag)						\
	__asm__ __volatile__("csrw mstatus, %0" :: "r"(flag) : "memory")

int __get_active_irq(void);
int __in_interrupt(void);
void irq_dispatch(unsigned int cause);

int register_isr(int lvector, void (*handler)(int));
int register_isr_register(int lvector, int (*f)(int, void (*)(int)), int force);
int unregister_isr(int lvector);
void nvic_enable(int nvec, int on);
void nvic_pri_set(int nvec, int pri);

#endif /* __RISCV_INTERRUPT_H__ */
