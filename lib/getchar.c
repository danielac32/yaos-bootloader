#include <io.h>
#include <kernel/syscall.h>

int getc()
{
	int c = -1;

	if (!read(stdin, &c, 1))
		c = -1;

	return c;
}

int (*getchar)() = getc;
