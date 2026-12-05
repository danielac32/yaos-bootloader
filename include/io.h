#ifndef __IO_H__
#define __IO_H__

#define MASK(v, mask)			((v) & (mask))
#define MASK_RESET(v, mask)		((v) & ~(mask))
#define MASK_SET(v, mask)		((v) | (mask))

#define sbi(v, bit)			(v |= (1 << (bit)))
#define cbi(v, bit)			(v &= ~(1 << (bit)))
#define gbi(v, bit)			(((v) >> (bit)) & 1)

#define barrier()			__asm__ __volatile__("" ::: "memory")

#include <asm/io.h>
#include <asm/pinmap.h>

int stdin, stdout, stderr;

#include <types.h>
#include <stdarg.h>

extern int _doprnt(const char *fmt, va_list ap,
		   int (*putc_func)(int, uintptr_t), uintptr_t putc_arg);
extern int sscanf(const char *s, const char *format, ...);
extern int vsscanf(const char *s, const char *format, va_list ap);
extern size_t printk(const char *format, ...);
extern size_t printf(const char *format, ...);
extern size_t sprintf(char *out, const char *format, ...);
extern size_t snprintf(char *out, size_t n, const char *format, ...);
extern size_t fprintf(int fd, const char *format, ...);
extern size_t vprintf(const char *format, va_list ap);
extern size_t vsprintf(char *out, const char *format, va_list ap);
extern size_t vsnprintf(char *out, size_t n, const char *format, va_list ap);
extern size_t vfprintf(int fd, const char *format, va_list ap);
extern void fputc(int fd, int c);
extern int fgetc(int fd);
extern char *fgets(char *s, int n, int fd);
extern int fputs(const char *s, int fd);
extern void putc(int c);
extern void (*putchar)(int c);
extern int getc();
extern int (*getchar)();
extern void puts(const char *s);

#include <fs/fs.h>
#include <kernel/interrupt.h>
#include <drivers/gpio.h>

#define in_interrupt()			__in_interrupt()
#define is_interrupt_disabled()		(__get_primask() & 1)

#endif /* __IO_H__ */
