/*
 * Small lexical analyzer for the YaOS shell.
 * Splits a command line into tokens, honouring single and double quotes.
 */

#include <types.h>
#include <stdbool.h>

#include "shell.h"

#define is_space(c)	((c) == ' ' || (c) == '\t')
#define is_eol(c)	((c) == '\0' || (c) == '\n' || (c) == '\r')

static bool is_special(char c)
{
	return c == '>' || c == '<' || c == '&' || c == '|' || c == ';';
}

short lexan(char *line, unsigned short linelen, char *tokbuf, char *tok[])
{
	unsigned short ntok = 0;
	unsigned short i = 0;

	while (i < linelen && ntok < SHELL_MAXTOK) {
		char quote;

		while (i < linelen && is_space(line[i]))
			i++;

		if (i >= linelen || is_eol(line[i]))
			break;

		tok[ntok] = tokbuf;

		if (line[i] == '"' || line[i] == '\'') {
			quote = line[i++];
			while (i < linelen && line[i] != quote && !is_eol(line[i]))
				*tokbuf++ = line[i++];
			if (i < linelen && line[i] == quote)
				i++;
			else
				return -1;
		} else if (is_special(line[i])) {
			*tokbuf++ = line[i++];
		} else {
			while (i < linelen && !is_space(line[i]) &&
			       !is_eol(line[i]) && !is_special(line[i]) &&
			       line[i] != '"' && line[i] != '\'')
				*tokbuf++ = line[i++];
		}

		*tokbuf++ = '\0';
		ntok++;
	}

	return (short)ntok;
}
