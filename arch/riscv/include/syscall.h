#ifndef __RISCV_SYSCALL_H__
#define __RISCV_SYSCALL_H__

#ifndef SYSCALL_NR
#define SYSCALL_NR 0
#endif

#define svc(n)

/* Real `ecall` based system call gate. Implemented in arch/riscv/stubs.c. */
int syscall(int n, ...);

void syscall_delegate_callback(void);
void syscall_delegate_atomic(void *func, void *sp, void *flag);

#endif /* __RISCV_SYSCALL_H__ */
