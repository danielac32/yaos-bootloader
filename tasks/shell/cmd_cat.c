#include <foundation.h>
#include "shell.h"
#include "fsutil.h"
#include "fat_filelib.h"

#include <string.h>

static int cat_stream(void *f, bool number, bool number_nonblank, int *lineno)
{
	int c;
	bool at_start = TRUE;

	while ((c = fl_fgetc(f)) >= 0) {
		if (at_start) {
			bool blank = (c == '\n');
			if (number_nonblank ? !blank : number)
				printf("%6d\t", ++(*lineno));
			at_start = FALSE;
		}
		putchar(c);
		if (c == '\n')
			at_start = TRUE;
	}

	return OK;
}

static int cmd_cat(int argc, char **argv)
{
	char path[FS_PATH_MAX];
	bool number = FALSE;
	bool number_nonblank = FALSE;
	int lineno = 0;
	int i = 1;
	int rc = OK;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s [-n] [-b] FILE...\n\n", argv[0]);
		printf("Description:\n");
		printf("\tWrites each FILE to standard output.\n");
		printf("Options:\n");
		printf("\t-n\tnumber all output lines\n");
		printf("\t-b\tnumber non-blank output lines\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	for (; i < argc; i++) {
		if (strcmp(argv[i], "--") == 0) {
			i++;
			break;
		}
		if (argv[i][0] == '-' && argv[i][1] != '\0') {
			int k;
			for (k = 1; argv[i][k] != '\0'; k++) {
				if (argv[i][k] == 'n')
					number = TRUE;
				else if (argv[i][k] == 'b')
					number_nonblank = TRUE;
				else {
					fprintf(stderr, "%s: invalid option '%s'\n",
						argv[0], argv[i]);
					return SYSERR;
				}
			}
		} else {
			break;
		}
	}

	if (i >= argc) {
		fprintf(stderr, "%s: missing operand\n", argv[0]);
		fprintf(stderr, "Try '%s --help' for more information\n",
			argv[0]);
		return SYSERR;
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	for (; i < argc; i++) {
		void *f;

		if (!fs_resolve(argv[i], path, sizeof(path))) {
			fprintf(stderr, "%s: path too long\n", argv[0]);
			rc = SYSERR;
			continue;
		}

		if (fl_is_dir(path)) {
			fprintf(stderr, "%s: %s: is a directory\n",
				argv[0], path);
			rc = SYSERR;
			continue;
		}

		f = fl_fopen(path, "r");
		if (f == NULL) {
			fprintf(stderr, "%s: %s: cannot open\n",
				argv[0], path);
			rc = SYSERR;
			continue;
		}

		cat_stream(f, number, number_nonblank, &lineno);
		fl_fclose(f);
	}

	return rc;
}
REGISTER_CMD(cat, cmd_cat, "cat [-n] [-b] file...");
