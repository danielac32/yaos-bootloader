#include <kernel/task.h>
#include <asm/context.h>
#include <string.h>

void set_task_context_hard(struct task *p, void *addr)
{
	int i;
	unsigned int gp;
	__asm__ __volatile__("mv %0, gp" : "=r"(gp));
	/* hard frame: 18 words as per struct regs hard part */
	*(--p->mm.sp) = (unsigned int)addr;      /* mepc */
	*(--p->mm.sp) = 0;                        /* tp */
	*(--p->mm.sp) = gp;                       /* gp */
	for (i = 0; i < 7; i++) *(--p->mm.sp) = 0; /* t6..t0 */
	for (i = 0; i < 8; i++) *(--p->mm.sp) = 0; /* a7..a0 */
}

void set_task_context_soft(struct task *p)
{
	int i;
	*(--p->mm.sp) = DEFAULT_PSR;              /* mstatus */
	for (i = 0; i < 12; i++) *(--p->mm.sp) = 0; /* s11..s0 */
	*(--p->mm.sp) = 0;                        /* ra */
}

void set_task_context(struct task *p, void *addr)
{
	int i;
	/* pad to 16-byte aligned frame (272 bytes = 68 words) */
	*(--p->mm.sp) = 0;
	*(--p->mm.sp) = 0;
	*(--p->mm.sp) = 0;
	/* FPU: fcsr + f31..f0 (33 words) */
	*(--p->mm.sp) = 0; /* fcsr */
	for (i = 31; i >= 0; i--) *(--p->mm.sp) = 0; /* f31..f0 */
	set_task_context_hard(p, addr);
	set_task_context_soft(p);
}

#include <kernel/sched.h>

void schedule_core(void);

unsigned int *sched_switch(unsigned int *sp)
{
	current->mm.sp = sp;
	schedule_core();
	return current->mm.sp;
}

#include <foundation.h>
#include <asm/sysclk.h>
#include <kernel/systick.h>

volatile int preempt_enabled = 0;

void timer_irq_handler(void)
{
	mtimecmp_write(mtime_read() + get_sysclk_period());
	extern void update_tick(unsigned int delta);
	update_tick(1);
}

extern void __putc_debug(int c);
extern int syscall_dispatch(long n, long a1, long a2, long a3, long a4);

/*
 * Handle an `ecall` trap.  regs[] is the 272-byte frame built by trap_handler:
 *   regs[14..18] = a0..a4, regs[31] = mepc.
 */
void syscall_trap(unsigned int *regs)
{
	regs[14] = (unsigned int)syscall_dispatch((long)regs[14],
			(long)regs[15], (long)regs[16],
			(long)regs[17], (long)regs[18]);
	regs[31] += 4; /* skip the ecall instruction */
}

static void fault_hex(unsigned int v)
{
	int i;

	for (i = 28; i >= 0; i -= 4) {
		int d = (v >> i) & 0xf;
		__putc_debug(d < 10 ? '0' + d : 'a' + d - 10);
	}
}

void __attribute__((noreturn)) fault_trap(unsigned int cause, unsigned int *regs)
{
	unsigned int mtval;
	const char *s = "\n[fault] mcause=";

	__asm__ __volatile__("csrr %0, mtval" : "=r"(mtval));

	while (*s)
		__putc_debug(*s++);
	fault_hex(cause);
	s = " mepc=";
	while (*s)
		__putc_debug(*s++);
	fault_hex(regs[31]);
	s = " mtval=";
	while (*s)
		__putc_debug(*s++);
	fault_hex(mtval);
	__putc_debug('\n');

	freeze();
	for (;;)
		;
}

void __attribute__((naked, aligned(64))) trap_handler(void)
{
	__asm__ __volatile__(
		"addi sp, sp, -272\n"
		"sw ra,   0(sp)\n"
		"sw s0,   4(sp)\n"
		"sw s1,   8(sp)\n"
		"sw s2,  12(sp)\n"
		"sw s3,  16(sp)\n"
		"sw s4,  20(sp)\n"
		"sw s5,  24(sp)\n"
		"sw s6,  28(sp)\n"
		"sw s7,  32(sp)\n"
		"sw s8,  36(sp)\n"
		"sw s9,  40(sp)\n"
		"sw s10, 44(sp)\n"
		"sw s11, 48(sp)\n"
		"sw t0,  88(sp)\n"
		"csrr t0, mstatus\n"
		"sw t0,  52(sp)\n"
		"sw a0,  56(sp)\n"
		"sw a1,  60(sp)\n"
		"sw a2,  64(sp)\n"
		"sw a3,  68(sp)\n"
		"sw a4,  72(sp)\n"
		"sw a5,  76(sp)\n"
		"sw a6,  80(sp)\n"
		"sw a7,  84(sp)\n"
		"sw t1,  92(sp)\n"
		"sw t2,  96(sp)\n"
		"sw t3, 100(sp)\n"
		"sw t4, 104(sp)\n"
		"sw t5, 108(sp)\n"
		"sw t6, 112(sp)\n"
		"sw gp, 116(sp)\n"
		"sw tp, 120(sp)\n"
		"csrr t0, mepc\n"
		"sw t0, 124(sp)\n"
		/* save fpu */
		"fsw f0, 128(sp)\n" "fsw f1, 132(sp)\n" "fsw f2, 136(sp)\n" "fsw f3, 140(sp)\n"
		"fsw f4, 144(sp)\n" "fsw f5, 148(sp)\n" "fsw f6, 152(sp)\n" "fsw f7, 156(sp)\n"
		"fsw f8, 160(sp)\n" "fsw f9, 164(sp)\n" "fsw f10,168(sp)\n" "fsw f11,172(sp)\n"
		"fsw f12,176(sp)\n" "fsw f13,180(sp)\n" "fsw f14,184(sp)\n" "fsw f15,188(sp)\n"
		"fsw f16,192(sp)\n" "fsw f17,196(sp)\n" "fsw f18,200(sp)\n" "fsw f19,204(sp)\n"
		"fsw f20,208(sp)\n" "fsw f21,212(sp)\n" "fsw f22,216(sp)\n" "fsw f23,220(sp)\n"
		"fsw f24,224(sp)\n" "fsw f25,228(sp)\n" "fsw f26,232(sp)\n" "fsw f27,236(sp)\n"
		"fsw f28,240(sp)\n" "fsw f29,244(sp)\n" "fsw f30,248(sp)\n" "fsw f31,252(sp)\n"
		"csrr t0, fcsr\n" "sw t0, 256(sp)\n"

		"csrr a0, mcause\n"
		"srli t1, a0, 31\n"       /* interrupt bit */
		"beqz t1, .Lyaos_exc\n"
		/* interrupt: code = mcause & 0xfff */
		"slli t1, a0, 20\n"
		"srli t1, t1, 20\n"
		"li t2, 7\n"              /* machine timer */
		"bne t1, t2, .Lyaos_extirq\n"
		"call timer_irq_handler\n"
		"j .Lyaos_irqdone\n"
		".Lyaos_extirq:\n"
		"mv a0, t1\n"
		"call irq_dispatch\n"
		".Lyaos_irqdone:\n"
		"la t0, preempt_enabled\n"
		"lw t0, 0(t0)\n"
		"beqz t0, .Lyaos_restore\n"
		"mv a0, sp\n"
		"call sched_switch\n"
		"mv sp, a0\n"
		"j .Lyaos_restore\n"
		".Lyaos_exc:\n"
		/* CLIC puts mode bits in the upper mcause bits; keep the cause only */
		"slli t1, a0, 20\n"
		"srli t1, t1, 20\n"
		/* ecall from M-mode (11) or U-mode (8) */
		"li t2, 11\n"
		"beq t1, t2, .Lyaos_ecall\n"
		"li t2, 8\n"
		"beq t1, t2, .Lyaos_ecall\n"
		"mv a0, t1\n"
		"mv a1, sp\n"
		"call fault_trap\n"
		".Lyaos_fhang:\n"
		"wfi\n"
		"j .Lyaos_fhang\n"
		".Lyaos_ecall:\n"
		"mv a0, sp\n"
		"call syscall_trap\n"
		"j .Lyaos_restore\n"
		".Lyaos_restore:\n"

		/* restore */
		"lw ra,   0(sp)\n"
		"lw s0,   4(sp)\n"
		"lw s1,   8(sp)\n"
		"lw s2,  12(sp)\n"
		"lw s3,  16(sp)\n"
		"lw s4,  20(sp)\n"
		"lw s5,  24(sp)\n"
		"lw s6,  28(sp)\n"
		"lw s7,  32(sp)\n"
		"lw s8,  36(sp)\n"
		"lw s9,  40(sp)\n"
		"lw s10, 44(sp)\n"
		"lw s11, 48(sp)\n"
		"lw t0,  52(sp)\n"
		"csrw mstatus, t0\n"
		"lw a0,  56(sp)\n"
		"lw a1,  60(sp)\n"
		"lw a2,  64(sp)\n"
		"lw a3,  68(sp)\n"
		"lw a4,  72(sp)\n"
		"lw a5,  76(sp)\n"
		"lw a6,  80(sp)\n"
		"lw a7,  84(sp)\n"
		"lw t1,  92(sp)\n"
		"lw t2,  96(sp)\n"
		"lw t3, 100(sp)\n"
		"lw t4, 104(sp)\n"
		"lw t5, 108(sp)\n"
		"lw t6, 112(sp)\n"
		"lw gp, 116(sp)\n"
		"lw tp, 120(sp)\n"
		"lw t0, 124(sp)\n"
		"csrw mepc, t0\n"
		"flw f0, 128(sp)\n" "flw f1, 132(sp)\n" "flw f2, 136(sp)\n" "flw f3, 140(sp)\n"
		"flw f4, 144(sp)\n" "flw f5, 148(sp)\n" "flw f6, 152(sp)\n" "flw f7, 156(sp)\n"
		"flw f8, 160(sp)\n" "flw f9, 164(sp)\n" "flw f10,168(sp)\n" "flw f11,172(sp)\n"
		"flw f12,176(sp)\n" "flw f13,180(sp)\n" "flw f14,184(sp)\n" "flw f15,188(sp)\n"
		"flw f16,192(sp)\n" "flw f17,196(sp)\n" "flw f18,200(sp)\n" "flw f19,204(sp)\n"
		"flw f20,208(sp)\n" "flw f21,212(sp)\n" "flw f22,216(sp)\n" "flw f23,220(sp)\n"
		"flw f24,224(sp)\n" "flw f25,228(sp)\n" "flw f26,232(sp)\n" "flw f27,236(sp)\n"
		"flw f28,240(sp)\n" "flw f29,244(sp)\n" "flw f30,248(sp)\n" "flw f31,252(sp)\n"
		"lw t0, 256(sp)\n" "csrw fcsr, t0\n"
		"lw t0,  88(sp)\n"
		"addi sp, sp, 272\n"
		"mret\n"
	);
}

void __attribute__((naked, noreturn, used)) __riscv_ret_from_exc(void)
{
	__asm__ __volatile__(
		"lw ra,   0(sp)\n"
		"lw s0,   4(sp)\n"
		"lw s1,   8(sp)\n"
		"lw s2,  12(sp)\n"
		"lw s3,  16(sp)\n"
		"lw s4,  20(sp)\n"
		"lw s5,  24(sp)\n"
		"lw s6,  28(sp)\n"
		"lw s7,  32(sp)\n"
		"lw s8,  36(sp)\n"
		"lw s9,  40(sp)\n"
		"lw s10, 44(sp)\n"
		"lw s11, 48(sp)\n"
		"lw t0,  52(sp)\n"
		"csrw mstatus, t0\n"
		"lw a0,  56(sp)\n"
		"lw a1,  60(sp)\n"
		"lw a2,  64(sp)\n"
		"lw a3,  68(sp)\n"
		"lw a4,  72(sp)\n"
		"lw a5,  76(sp)\n"
		"lw a6,  80(sp)\n"
		"lw a7,  84(sp)\n"
		"lw t1,  92(sp)\n"
		"lw t2,  96(sp)\n"
		"lw t3, 100(sp)\n"
		"lw t4, 104(sp)\n"
		"lw t5, 108(sp)\n"
		"lw t6, 112(sp)\n"
		"lw gp, 116(sp)\n"
		"lw tp, 120(sp)\n"
		"lw t0, 124(sp)\n"
		"csrw mepc, t0\n"
		"flw f0, 128(sp)\n"
		"flw f1, 132(sp)\n"
		"flw f2, 136(sp)\n"
		"flw f3, 140(sp)\n"
		"flw f4, 144(sp)\n"
		"flw f5, 148(sp)\n"
		"flw f6, 152(sp)\n"
		"flw f7, 156(sp)\n"
		"flw f8, 160(sp)\n"
		"flw f9, 164(sp)\n"
		"flw f10, 168(sp)\n"
		"flw f11, 172(sp)\n"
		"flw f12, 176(sp)\n"
		"flw f13, 180(sp)\n"
		"flw f14, 184(sp)\n"
		"flw f15, 188(sp)\n"
		"flw f16, 192(sp)\n"
		"flw f17, 196(sp)\n"
		"flw f18, 200(sp)\n"
		"flw f19, 204(sp)\n"
		"flw f20, 208(sp)\n"
		"flw f21, 212(sp)\n"
		"flw f22, 216(sp)\n"
		"flw f23, 220(sp)\n"
		"flw f24, 224(sp)\n"
		"flw f25, 228(sp)\n"
		"flw f26, 232(sp)\n"
		"flw f27, 236(sp)\n"
		"flw f28, 240(sp)\n"
		"flw f29, 244(sp)\n"
		"flw f30, 248(sp)\n"
		"flw f31, 252(sp)\n"
		"lw t0, 256(sp)\n"
		"csrw fcsr, t0\n"
		"lw t0,  88(sp)\n"
		"addi sp, sp, 272\n"
		"mret\n"
	);
}

void __attribute__((naked, used)) sys_schedule(void)
{
	__asm__ __volatile__(
		/* save context: 260 bytes (struct regs layout incl. FPU) */
		"addi sp, sp, -272\n"
		"sw ra,   0(sp)\n"
		"sw s0,   4(sp)\n"
		"sw s1,   8(sp)\n"
		"sw s2,  12(sp)\n"
		"sw s3,  16(sp)\n"
		"sw s4,  20(sp)\n"
		"sw s5,  24(sp)\n"
		"sw s6,  28(sp)\n"
		"sw s7,  32(sp)\n"
		"sw s8,  36(sp)\n"
		"sw s9,  40(sp)\n"
		"sw s10, 44(sp)\n"
		"sw s11, 48(sp)\n"
		"sw t0,  88(sp)\n"    /* save t0 before using as scratch */
		"sw t1,  92(sp)\n"
		"sw t2,  96(sp)\n"
		/*
		 * Voluntary switches happen in M-mode, but after the mret that
		 * started this task mstatus.MPP is 0.  If we saved that verbatim,
		 * the mret on resume would drop to U-mode and the instruction
		 * fetch would fault.  Synthesise a trap-like status: MPP=M,
		 * MPIE=old MIE, MIE=0, so mret returns to M-mode and restores
		 * the interrupt-enable state the caller had.
		 */
		"csrr t0, mstatus\n"
		"srli t2, t0, 3\n"    /* old MIE -> bit 0 */
		"andi t2, t2, 1\n"
		"slli t2, t2, 7\n"    /* -> MPIE (bit 7) */
		"li t1, 0x1888\n"     /* MPP | MPIE | MIE */
		"not t1, t1\n"
		"and t0, t0, t1\n"
		"or t0, t0, t2\n"
		"li t1, 0x1800\n"     /* MPP = 3 (M-mode) */
		"or t0, t0, t1\n"
		"sw t0,  52(sp)\n"    /* mstatus */
		/* Keep the scheduler atomic.  The caller's MIE is preserved in
		 * MPIE above, so the new task's mret restores it. */
		"csrci mstatus, 8\n"
		"sw a0,  56(sp)\n"
		"sw a1,  60(sp)\n"
		"sw a2,  64(sp)\n"
		"sw a3,  68(sp)\n"
		"sw a4,  72(sp)\n"
		"sw a5,  76(sp)\n"
		"sw a6,  80(sp)\n"
		"sw a7,  84(sp)\n"
		"sw t3, 100(sp)\n"
		"sw t4, 104(sp)\n"
		"sw t5, 108(sp)\n"
		"sw t6, 112(sp)\n"
		"sw gp, 116(sp)\n"
		"sw tp, 120(sp)\n"
		"sw ra, 124(sp)\n"    /* mepc = return address */
		"fsw f0, 128(sp)\n"
		"fsw f1, 132(sp)\n"
		"fsw f2, 136(sp)\n"
		"fsw f3, 140(sp)\n"
		"fsw f4, 144(sp)\n"
		"fsw f5, 148(sp)\n"
		"fsw f6, 152(sp)\n"
		"fsw f7, 156(sp)\n"
		"fsw f8, 160(sp)\n"
		"fsw f9, 164(sp)\n"
		"fsw f10, 168(sp)\n"
		"fsw f11, 172(sp)\n"
		"fsw f12, 176(sp)\n"
		"fsw f13, 180(sp)\n"
		"fsw f14, 184(sp)\n"
		"fsw f15, 188(sp)\n"
		"fsw f16, 192(sp)\n"
		"fsw f17, 196(sp)\n"
		"fsw f18, 200(sp)\n"
		"fsw f19, 204(sp)\n"
		"fsw f20, 208(sp)\n"
		"fsw f21, 212(sp)\n"
		"fsw f22, 216(sp)\n"
		"fsw f23, 220(sp)\n"
		"fsw f24, 224(sp)\n"
		"fsw f25, 228(sp)\n"
		"fsw f26, 232(sp)\n"
		"fsw f27, 236(sp)\n"
		"fsw f28, 240(sp)\n"
		"fsw f29, 244(sp)\n"
		"fsw f30, 248(sp)\n"
		"fsw f31, 252(sp)\n"
		"csrr t0, fcsr\n"
		"sw t0, 256(sp)\n"

		/* switch: a0 = sp, call sched_switch(sp) -> returns new sp */
		"mv a0, sp\n"
		"call sched_switch\n"
		"mv sp, a0\n"

		/* restore context */
		"lw ra,   0(sp)\n"
		"lw s0,   4(sp)\n"
		"lw s1,   8(sp)\n"
		"lw s2,  12(sp)\n"
		"lw s3,  16(sp)\n"
		"lw s4,  20(sp)\n"
		"lw s5,  24(sp)\n"
		"lw s6,  28(sp)\n"
		"lw s7,  32(sp)\n"
		"lw s8,  36(sp)\n"
		"lw s9,  40(sp)\n"
		"lw s10, 44(sp)\n"
		"lw s11, 48(sp)\n"
		"lw t0,  52(sp)\n"    /* mstatus */
		"csrw mstatus, t0\n"
		"lw a0,  56(sp)\n"
		"lw a1,  60(sp)\n"
		"lw a2,  64(sp)\n"
		"lw a3,  68(sp)\n"
		"lw a4,  72(sp)\n"
		"lw a5,  76(sp)\n"
		"lw a6,  80(sp)\n"
		"lw a7,  84(sp)\n"
		"lw t1,  92(sp)\n"
		"lw t2,  96(sp)\n"
		"lw t3, 100(sp)\n"
		"lw t4, 104(sp)\n"
		"lw t5, 108(sp)\n"
		"lw t6, 112(sp)\n"
		"lw gp, 116(sp)\n"
		"lw tp, 120(sp)\n"
		"lw t0, 124(sp)\n"    /* mepc */
		"csrw mepc, t0\n"
		"flw f0, 128(sp)\n"
		"flw f1, 132(sp)\n"
		"flw f2, 136(sp)\n"
		"flw f3, 140(sp)\n"
		"flw f4, 144(sp)\n"
		"flw f5, 148(sp)\n"
		"flw f6, 152(sp)\n"
		"flw f7, 156(sp)\n"
		"flw f8, 160(sp)\n"
		"flw f9, 164(sp)\n"
		"flw f10, 168(sp)\n"
		"flw f11, 172(sp)\n"
		"flw f12, 176(sp)\n"
		"flw f13, 180(sp)\n"
		"flw f14, 184(sp)\n"
		"flw f15, 188(sp)\n"
		"flw f16, 192(sp)\n"
		"flw f17, 196(sp)\n"
		"flw f18, 200(sp)\n"
		"flw f19, 204(sp)\n"
		"flw f20, 208(sp)\n"
		"flw f21, 212(sp)\n"
		"flw f22, 216(sp)\n"
		"flw f23, 220(sp)\n"
		"flw f24, 224(sp)\n"
		"flw f25, 228(sp)\n"
		"flw f26, 232(sp)\n"
		"flw f27, 236(sp)\n"
		"flw f28, 240(sp)\n"
		"flw f29, 244(sp)\n"
		"flw f30, 248(sp)\n"
		"flw f31, 252(sp)\n"
		"lw t0, 256(sp)\n"
		"csrw fcsr, t0\n"

		"lw t0,  88(sp)\n"    /* restore t0 last */
		"addi sp, sp, 272\n"
		"mret\n"
	);
}
