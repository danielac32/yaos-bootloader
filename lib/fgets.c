#include <io.h>

#ifndef EOF
#define EOF	(-1)
#endif

char *fgets(char *s, int n, int fd)
{
	int c = EOF;
	char *cs = s;

	while ((--n > 0) && ((c = fgetc(fd)) != EOF)) {
		*cs++ = c;
		if (c == '\n')
			break;
	}

	if (c == EOF && cs == s)
		return NULL;

	*cs = '\0';
	return s;
}
