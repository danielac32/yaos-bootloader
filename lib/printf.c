/*
 * Formatted output for YaOS.
 *
 * The conversion engine is Xinu's libxc _doprnt(), ported as lib/doprnt.c.
 * These wrappers only provide the character sink for the console, a device
 * descriptor, or an in-memory string.
 */

#include <io.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

struct doprnt_out {
	char *buf;
	size_t size;
	size_t pos;
	int fd;
	bool to_string;
	bool debug;
	bool fd_out;
};

static int doprnt_putc(int c, uintptr_t arg)
{
	struct doprnt_out *o = (struct doprnt_out *)arg;

	if (o->to_string) {
		if (o->size > 0 && o->pos + 1 < o->size)
			o->buf[o->pos++] = (char)c;
	} else if (o->debug) {
		extern void __putc_debug(int c);

		__putc_debug(c);
	} else if (o->fd_out) {
		fputc(o->fd, c);
	} else {
		putchar(c);
	}

	return (unsigned char)c;
}

static size_t doprnt_out(const char *fmt, va_list args,
			 struct doprnt_out *o)
{
	int n = _doprnt(fmt, args, doprnt_putc, (uintptr_t)o);

	return (n < 0) ? 0 : (size_t)n;
}

size_t vprintf(const char *fmt, va_list args)
{
	struct doprnt_out o = { 0 };

	return doprnt_out(fmt, args, &o);
}

size_t vsprintf(char *to, const char *fmt, va_list args)
{
	struct doprnt_out o = { 0 };

	o.buf = to;
	o.size = (size_t)-1;
	o.to_string = true;

	doprnt_out(fmt, args, &o);

	if (to)
		to[o.pos] = '\0';

	return o.pos;
}

size_t vsnprintf(char *to, size_t maxlen, const char *fmt, va_list args)
{
	struct doprnt_out o = { 0 };

	o.buf = to;
	o.size = (to != NULL) ? maxlen : 0;
	o.to_string = true;

	size_t n = doprnt_out(fmt, args, &o);

	if (to != NULL && maxlen > 0)
		to[o.pos] = '\0';

	return n;
}

size_t vfprintf(int fd, const char *fmt, va_list args)
{
	struct doprnt_out o = { 0 };

	o.fd = fd;
	o.fd_out = true;

	return doprnt_out(fmt, args, &o);
}

size_t printf(const char *fmt, ...)
{
	va_list args;
	size_t n;

	va_start(args, fmt);
	n = vprintf(fmt, args);
	va_end(args);

	return n;
}

size_t sprintf(char *to, const char *fmt, ...)
{
	va_list args;
	size_t n;

	va_start(args, fmt);
	n = vsprintf(to, fmt, args);
	va_end(args);

	return n;
}

size_t snprintf(char *to, size_t maxlen, const char *fmt, ...)
{
	va_list args;
	size_t n;

	va_start(args, fmt);
	n = vsnprintf(to, maxlen, fmt, args);
	va_end(args);

	return n;
}

size_t fprintf(int fd, const char *fmt, ...)
{
	va_list args;
	size_t n;

	va_start(args, fmt);
	n = vfprintf(fd, fmt, args);
	va_end(args);

	return n;
}

size_t printk(const char *fmt, ...)
{
	struct doprnt_out o = { 0 };
	va_list args;
	size_t n;

	if (!stdout)
		return 0;

	o.debug = true;

	va_start(args, fmt);
	n = doprnt_out(fmt, args, &o);
	va_end(args);

	return n;
}
