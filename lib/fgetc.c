#include <io.h>
#include <kernel/syscall.h>

#ifndef EOF
#define EOF	(-1)
#endif

int fgetc(int fd)
{
	unsigned char c;

	if (read(fd, &c, 1) != 1)
		return EOF;

	return c;
}
