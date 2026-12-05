#include <foundation.h>
#include "shell.h"
#include "fsutil.h"
#include "fat_filelib.h"

#include <string.h>

#define LS_MAX_PATHS 32

static int ls_one(const char *what, const char *path, bool longfmt, bool all,
		  bool header)
{
	FL_DIR dir;
	fl_dirent ent;
	unsigned count = 0;
	unsigned long total = 0;

	if (fl_is_dir(path)) {
		if (header)
			printf("%s:\n", what);

		if (fl_opendir(path, &dir) == NULL) {
			fprintf(stderr, "ls: %s: cannot open directory\n", path);
			return SYSERR;
		}

		while (fl_readdir(&dir, &ent) == 0) {
			if (!all && (strcmp(ent.filename, ".") == 0 ||
				     strcmp(ent.filename, "..") == 0))
				continue;

			if (longfmt) {
				if (ent.is_dir) {
					printf("%10s  %s/\n", "<DIR>",
					       ent.filename);
				} else {
					printf("%10lu  %s\n",
					       (unsigned long)ent.size,
					       ent.filename);
					total += ent.size;
				}
			} else {
				printf("%s%s\n", ent.filename,
				       ent.is_dir ? "/" : "");
			}
			count++;
		}

		fl_closedir(&dir);

		if (longfmt)
			printf("%u item(s), %lu byte(s)\n", count, total);
	} else {
		printf("%s\n", what);
	}

	return OK;
}

static int cmd_ls(int argc, char **argv)
{
	bool longfmt = FALSE;
	bool all = FALSE;
	char *paths[LS_MAX_PATHS];
	int npaths = 0;
	char path[FS_PATH_MAX];
	int i;
	int rc = OK;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s [-l] [-a] [PATH...]\n\n", argv[0]);
		printf("Description:\n");
		printf("\tLists the contents of each PATH (default '.').\n");
		printf("Options:\n");
		printf("\t-l\tlong format (size in bytes)\n");
		printf("\t-a\tinclude entries starting with '.' ('.', '..')\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--") == 0) {
			for (i++; i < argc; i++) {
				if (npaths < LS_MAX_PATHS)
					paths[npaths++] = argv[i];
			}
			break;
		}

		if (argv[i][0] == '-' && argv[i][1] != '\0') {
			int k;
			for (k = 1; argv[i][k] != '\0'; k++) {
				if (argv[i][k] == 'l')
					longfmt = TRUE;
				else if (argv[i][k] == 'a')
					all = TRUE;
				else {
					fprintf(stderr, "%s: invalid option '%s'\n",
						argv[0], argv[i]);
					fprintf(stderr,
						"Try '%s --help' for more information\n",
						argv[0]);
					return SYSERR;
				}
			}
		} else if (npaths < LS_MAX_PATHS) {
			paths[npaths++] = argv[i];
		}
	}

	if (npaths == 0) {
		static char dot[] = ".";
		paths[npaths++] = dot;
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	for (i = 0; i < npaths; i++) {
		bool header = (npaths > 1);

		if (!fs_resolve(paths[i], path, sizeof(path))) {
			fprintf(stderr, "%s: path too long\n", argv[0]);
			rc = SYSERR;
			continue;
		}

		if (ls_one(paths[i], path, longfmt, all, header) != OK)
			rc = SYSERR;
	}

	return rc;
}
REGISTER_CMD(ls, cmd_ls, "ls [-l] [-a] [path...]");
