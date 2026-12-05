#include <io.h>

int fputs(const char *s, int fd)
{
	for (; *s; s++)
		fputc(fd, *s);

	return 0;
}
