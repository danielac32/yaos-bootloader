#ifndef __RISCV_IO_H__
#define __RISCV_IO_H__

#include <types.h>

#define __nop()			__asm__ __volatile__("nop")
#define __ret()			__asm__ __volatile__("ret")
#define __ret_from_exc(offset) do { void __riscv_ret_from_exc(void); __riscv_ret_from_exc(); } while (0)

#define __dmb()			__asm__ __volatile__("fence rw, rw" ::: "memory")
#define __dsb()			__asm__ __volatile__("fence rw, rw" ::: "memory")
#define __isb()			__asm__ __volatile__("fence.i" ::: "memory")

#define __sei()			__asm__ __volatile__("csrsi mstatus, 8" ::: "memory")
#define __cli()			__asm__ __volatile__("csrci mstatus, 8" ::: "memory")

static inline unsigned int __get_pc(void)
{
	unsigned int pc;
	__asm__ __volatile__("auipc %0, 0" : "=r"(pc));
	return pc;
}

unsigned int __get_sp(void);
unsigned int __get_usp(void);
static inline unsigned int __get_ksp(void) { return __get_sp(); }

static inline unsigned int __get_lr(void)
{
	unsigned int ra;
	__asm__ __volatile__("mv %0, ra" : "=r"(ra));
	return ra;
}

#define __get_ret_addr()	__get_lr()

static inline unsigned int __get_psr(void)
{
	unsigned int v;
	__asm__ __volatile__("csrr %0, mstatus" : "=r"(v));
	return v;
}

static inline unsigned int __get_primask(void)
{
	unsigned int v;
	__asm__ __volatile__("csrr %0, mstatus" : "=r"(v));
	return (v >> 3) & 1; /* MIE */
}

unsigned int __get_cntl(void);

#define __set_sp(sp)		__asm__ __volatile__("mv sp, %0" :: "r"(sp) : "memory")
#define __set_ksp(sp)		__set_sp(sp)
#define __set_usp(sp)		__set_sp(sp)

#define GET_BITBAND_ADDR(base, offset, bit) \
	((base) + ((offset) << 5) + ((bit) << 2))
#define GET_BITBAND(addr, bit) \
	GET_BITBAND_ADDR(((unsigned int)(addr) & 0xf0000000) \
			+ 0x02000000, \
			((unsigned int)(addr) & 0xfffff), bit)
#define BITBAND(addr, bit, on) \
	do { reg_t *__p = (reg_t *)(addr); \
	     if (on) *__p |= (1U << (bit)); else *__p &= ~(1U << (bit)); } while (0)

#include <asm/mach/io.h>

#endif /* __RISCV_IO_H__ */
