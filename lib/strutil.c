/*
 * Small libc helpers ported from Xinu's libxc and adapted to YaOS.
 */

#include <stdlib.h>
#include <string.h>

char *strdup(const char *s)
{
	size_t n;
	char *p;

	if (!s)
		return NULL;
	n = strlen(s) + 1;
	p = malloc(n);
	if (p)
		memcpy(p, s, n);
	return p;
}

size_t strspn(const char *s, const char *accept)
{
	size_t n = 0;

	while (s[n] && strchr(accept, s[n]))
		n++;
	return n;
}

size_t strcspn(const char *s, const char *reject)
{
	size_t n = 0;

	while (s[n] && !strchr(reject, s[n]))
		n++;
	return n;
}

char *strpbrk(const char *s, const char *accept)
{
	while (*s) {
		if (strchr(accept, *s))
			return (char *)s;
		s++;
	}
	return NULL;
}

long atol(const char *nptr)
{
	return strtol(nptr, NULL, 10);
}
