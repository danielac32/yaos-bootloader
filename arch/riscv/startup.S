.section .init
.globl _start
.type _start, @function
_start:
    /* Only core 0 boots the kernel */
    csrr t2, mhartid
    bnez t2, .Lpark

    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    /* Disable interrupts */
    csrci mstatus, 8

    /* Enable the FPU (mstatus.FS = 11) and clear fcsr, as Xinu does. */
    li t0, 0x6000
    csrs mstatus, t0
    csrw fcsr, zero

    /* Stack at top of L2MEM */
    la sp, _stack_top
    /* Copy .l2text from flash to L2MEM (flash driver runs from there).
     * Store via the uncached L2MEM alias (+0x40000000) so the bytes land in
     * L2MEM even when dcache is dirty/stale; then fence.i drops stale icache. */
    la t0, _l2text_loadaddr
    la t1, _l2text
    la t2, _el2text
    li t4, 0x40000000
    add t1, t1, t4
    add t2, t2, t4
.Lcopy_l2:
    bgeu t1, t2, .Lcopy_l2_done
    lw t3, 0(t0)
    sw t3, 0(t1)
    addi t0, t0, 4
    addi t1, t1, 4
    j .Lcopy_l2
.Lcopy_l2_done:
    fence
    fence.i
    /* Copy .data from flash to RAM */
    la t0, _data_loadaddr
    la t1, _data
    la t2, _edata
1:
    bgeu t1, t2, 2f
    lw t3, 0(t0)
    sw t3, 0(t1)
    addi t0, t0, 4
    addi t1, t1, 4
    j 1b
2:
    /* Clear .bss */
    la t0, _bss
    la t1, _ebss
3:
    bgeu t0, t1, 4f
    sw zero, 0(t0)
    addi t0, t0, 4
    j 3b
4:
    /* Jump to yaos kernel */
    call kernel_init

5:  wfi
    j 5b



.Lpark:
    wfi
    j .Lpark
.size _start, .-_start

/*
 * Raw ecall gate.  a0 = syscall number, a1..a4 = args, a0 = result.
 * Hand-written so the compiler cannot emit a variadic spill into the
 * caller's frame (sp+4..sp+28) before the ecall.
 */
.section .text
.globl syscall
.type syscall, @function
syscall:
    ecall
    ret
.size syscall, .-syscall
