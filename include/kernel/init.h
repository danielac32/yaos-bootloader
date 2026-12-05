#ifndef __INIT_H__
#define __INIT_H__

#define __init			__attribute__((section(".text.init"), used))

/*
 * Keep this portable: the old ARM-only trick of injecting
 * `,"ax",%progbits @` into the section name is invalid RISC-V assembly
 * (`@` is not a comment character there).  GCC infers the flags from the
 * `.text.` prefix just fine.
 */
#define REGISTER_INIT(func, order) \
	static void *init_##func \
	__attribute__((section(".text.init." #order), used)) = func

extern int kernel_init();

#endif /* __INIT_H__ */
