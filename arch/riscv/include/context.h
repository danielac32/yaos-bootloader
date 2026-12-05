#ifndef __RISCV_CONTEXT_H__
#define __RISCV_CONTEXT_H__

#include <types.h>

/* RISC-V context (RV32IMAFDC-compatible save area).
 * Layout matches set_task_context_hard/soft and sys_schedule.
 * FPU regs f0-f31 + fcsr appended for ESP32-P4 (FPU present). */
#define NR_CONTEXT_SOFT		14 /* ra,s0-s11,mstatus */
#define NR_CONTEXT_HARD		18 /* a0-a7,t0-t6,gp,tp,mepc */
#define NR_CONTEXT_FPU		33 /* f0-f31,fcsr */
#define NR_CONTEXT		(NR_CONTEXT_HARD + NR_CONTEXT_SOFT + NR_CONTEXT_FPU)
#define CONTEXT_SIZE		(NR_CONTEXT * WORD_SIZE)

#define INIT_IRQFLAG(flag)	((flag) = 0)

#define DEFAULT_PSR		0x3880U /* mstatus: MPIE=1, MPP=M, FS=Initial */
#define INDEX_A0		14 /* a0 in struct regs */
#define INDEX_PSR		13 /* mstatus in struct regs */

struct regs {
	/* soft */
	unsigned int ra;
	unsigned int s0;
	unsigned int s1;
	unsigned int s2;
	unsigned int s3;
	unsigned int s4;
	unsigned int s5;
	unsigned int s6;
	unsigned int s7;
	unsigned int s8;
	unsigned int s9;
	unsigned int s10;
	unsigned int s11;
	unsigned int mstatus;
	/* hard */
	unsigned int a0;
	unsigned int a1;
	unsigned int a2;
	unsigned int a3;
	unsigned int a4;
	unsigned int a5;
	unsigned int a6;
	unsigned int a7;
	unsigned int t0;
	unsigned int t1;
	unsigned int t2;
	unsigned int t3;
	unsigned int t4;
	unsigned int t5;
	unsigned int t6;
	unsigned int gp;
	unsigned int tp;
	unsigned int mepc;
	/* fpu */
	unsigned int f[32]; /* f0-f31 stored as 32-bit words */
	unsigned int fcsr;
};

#define __context_prepare()	__asm__ __volatile__("csrci mstatus, 8" ::: "memory")
#define __context_finish()	__asm__ __volatile__("csrsi mstatus, 8" ::: "memory")

/* For initial boot, we just switch stacks; real context switch done in C/asm later */
#define __context_save(task) do { \
	register unsigned int *__sp asm("sp"); \
	(task)->mm.sp = (unsigned int *)__sp; \
} while (0)

#define __context_restore(task) do { \
	__asm__ __volatile__("mv sp, %0" :: "r"((task)->mm.sp) : "memory"); \
} while (0)

#define __save_curr_context(regs)		do { (void)(regs); } while (0)
#define __set_retval(task, value)		do { if ((task)->mm.sp) (task)->mm.sp[INDEX_A0] = (unsigned int)(value); } while (0)
#define __set_args(task, _a0, _a1, _a2, _a3)	do { \
	if ((task)->mm.sp) { \
		(task)->mm.sp[INDEX_A0+0] = (unsigned int)(_a0); \
		(task)->mm.sp[INDEX_A0+1] = (unsigned int)(_a1); \
		(task)->mm.sp[INDEX_A0+2] = (unsigned int)(_a2); \
		(task)->mm.sp[INDEX_A0+3] = (unsigned int)(_a3); \
	} \
} while (0)

#define __wrapper_save_regs()
#define __wrapper_restore_regs_and_exec(addr)	((void (*)(void))(addr))()
#define __wrapper_jump(addr)			((void (*)(void))(addr))()

#endif /* __RISCV_CONTEXT_H__ */
