#include "shell.h"
#include <string.h>
#include <stdlib.h>
#include <foundation.h>
#include <resource.h>
#include <fs/fs.h>
#include <kernel/task.h>
#include <kernel/device.h>
#include <kernel/timer.h>

#include "fsutil.h"

#define MAXLEN		128

static unsigned int getline(int fd, char *buf, unsigned int maxlen)
{
	int c;
	unsigned int i = 0;

	do {
		while (read(fd, &c, 1) <= 0);

		switch ((char)c) {
		case (char)-1: /* no input */
		case 0x1b: /* extended ascii code */
		case '\t':
			break;
		case '\r':
		case '\n':
			c = '\n';
			break;
		case '\b':
		case 0x7f:
			if (i) {
				puts("\b \b");
				i--;
			}
			break;
		default:
			if (i < maxlen - 1) {
				buf[i++] = c;
				putchar(c);
			}
			break;
		}
	} while ((char)c != '\n');

	buf[i] = '\0';
	putchar('\n');

	return i;
}

static int runcmd(struct shell_cmd *cmd, int argc, char **argv)
{
	int ret = cmd->run(argc, argv);

	if (ret)
		printf(RC_STR_SHELL_USAGE "%s\n", cmd->usage);

	return ret;
}

/* TODO: add history functionality */
void shell()
{
	extern char _shell_cmdlist;
	static char buf[MAXLEN];
	static char last[MAXLEN];
	static char tokbuf[MAXLEN + SHELL_MAXTOK];
	static char *argv[SHELL_MAXTOK];
	struct shell_cmd *cmd;
	short ntok;
	int ret = 0;

	last[0] = '\0';

	printf(RC_STR_SHELL_WELCOME);

	int need_prompt = 1;
	do {
		if (need_prompt)
			printf("/> ");
		need_prompt = 1;

		if (!getline(stdin, buf, MAXLEN)) {
			need_prompt = 0;
			continue;
		}

		if (buf[0] == '.' && buf[1] == '\0' && last[0]) {
			strncpy(buf, last, MAXLEN - 1);
			buf[MAXLEN - 1] = '\0';
		} else {
			strncpy(last, buf, MAXLEN - 1);
			last[MAXLEN - 1] = '\0';
		}

		ntok = lexan(buf, strlen(buf), tokbuf, argv);
		if (ntok <= 0) {
			need_prompt = 0;
			continue;
		}

		for (cmd = (struct shell_cmd *)&_shell_cmdlist; cmd->name; cmd++) {
			if (!strcmp(cmd->name, argv[0])) {
				ret = runcmd(cmd, ntok, argv);
				break;
			}
		}

		if (!cmd->name)
			puts(RC_STR_SHELL_UNKNOWN);
	} while (ret != SHELL_EXIT);
}
REGISTER_TASK(shell, 0, DEFAULT_PRIORITY, 8192);
