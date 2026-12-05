#include <foundation.h>
#include "shell.h"
#include "fsutil.h"
#include "fat_filelib.h"

#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <kernel/mm.h>
#include <kernel/systick.h>
#include <drivers/sdblock.h>
#include "fat_table.h"

#define CP_MAX_ARGS	32
#define MV_MAX_ARGS	32

static int cmd_cd(int argc, char **argv)
{
	char path[FS_PATH_MAX];
	const char *arg;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s [DIR]\n\n", argv[0]);
		printf("Description:\n");
		printf("\tChanges the working directory to DIR.\n");
		printf("\tWithout DIR, changes to the root directory.\n");
		printf("Options:\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	if (argc > 2) {
		fprintf(stderr, "%s: too many arguments\n", argv[0]);
		fprintf(stderr, "Try '%s --help' for more information\n",
			argv[0]);
		return SYSERR;
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	arg = (argc == 2) ? argv[1] : "/";

	if (!fs_resolve(arg, path, sizeof(path))) {
		fprintf(stderr, "%s: path too long\n", argv[0]);
		return SYSERR;
	}

	if (!fl_is_dir(path)) {
		fprintf(stderr, "%s: %s: not a directory\n", argv[0], path);
		return SYSERR;
	}

	strlcpy(fs_cwd, path, sizeof(fs_cwd));
	return OK;
}
REGISTER_CMD(cd, cmd_cd, "cd [dir]");

static int cmd_pwd(int argc, char **argv)
{
	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s\n\n", argv[0]);
		printf("Description:\n");
		printf("\tPrints the current working directory.\n");
		printf("Options:\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	if (argc > 1) {
		fprintf(stderr, "%s: too many arguments\n", argv[0]);
		fprintf(stderr, "Try '%s --help' for more information\n",
			argv[0]);
		return SYSERR;
	}

	printf("%s\n", fs_cwd);
	return OK;
}
REGISTER_CMD(pwd, cmd_pwd, "print working directory");

static int cmd_touch(int argc, char **argv)
{
	bool no_create = FALSE;
	char path[FS_PATH_MAX];
	int i;
	int rc = OK;
	int nfiles = 0;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s [-c] FILE...\n\n", argv[0]);
		printf("Description:\n");
		printf("\tCreates each FILE if it does not exist.  Existing files are\n");
		printf("\tleft unchanged (no timestamp support).\n");
		printf("Options:\n");
		printf("\t-c\tdo not create any file\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	if (argc < 2) {
		fprintf(stderr, "%s: missing operand\n", argv[0]);
		fprintf(stderr, "Try '%s --help' for more information\n",
			argv[0]);
		return SYSERR;
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	for (i = 1; i < argc; i++) {
		void *f;

		if (argv[i][0] == '-' && argv[i][1] != '\0' &&
		    strcmp(argv[i], "--") != 0) {
			int k;
			for (k = 1; argv[i][k] != '\0'; k++) {
				if (argv[i][k] == 'c')
					no_create = TRUE;
				else if (argv[i][k] == 'a' ||
					 argv[i][k] == 'm')
					;	/* accepted, no effect */
				else {
					fprintf(stderr, "%s: invalid option '%s'\n",
						argv[0], argv[i]);
					rc = SYSERR;
				}
			}
			continue;
		}

		nfiles++;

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

		if (fs_exists(path))
			continue;

		if (no_create) {
			fprintf(stderr, "%s: %s: no such file\n",
				argv[0], path);
			rc = SYSERR;
			continue;
		}

		f = fl_fopen(path, "w");
		if (f == NULL) {
			fprintf(stderr, "%s: %s: cannot create\n",
				argv[0], path);
			rc = SYSERR;
			continue;
		}
		fl_fclose(f);
	}

	if (nfiles == 0) {
		fprintf(stderr, "%s: missing operand\n", argv[0]);
		return SYSERR;
	}

	return rc;
}
REGISTER_CMD(touch, cmd_touch, "touch [-c] file...");

static int cmd_rm(int argc, char **argv)
{
	bool recursive = FALSE;
	bool force = FALSE;
	char path[FS_PATH_MAX];
	int i;
	int rc = OK;
	int nfiles = 0;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s [-r] [-f] PATH...\n\n", argv[0]);
		printf("Description:\n");
		printf("\tRemoves each PATH.  Directories need -r.\n");
		printf("Options:\n");
		printf("\t-r\tremove directories and their contents\n");
		printf("\t-f\tignore missing files and never prompt\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	if (argc < 2) {
		fprintf(stderr, "%s: missing operand\n", argv[0]);
		fprintf(stderr, "Try '%s --help' for more information\n",
			argv[0]);
		return SYSERR;
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	for (i = 1; i < argc; i++) {
		if (argv[i][0] == '-' && argv[i][1] != '\0' &&
		    strcmp(argv[i], "--") != 0) {
			int k;
			for (k = 1; argv[i][k] != '\0'; k++) {
				if (argv[i][k] == 'r' || argv[i][k] == 'R')
					recursive = TRUE;
				else if (argv[i][k] == 'f')
					force = TRUE;
				else {
					fprintf(stderr, "%s: invalid option '%s'\n",
						argv[0], argv[i]);
					rc = SYSERR;
				}
			}
			continue;
		}

		nfiles++;

		if (!fs_resolve(argv[i], path, sizeof(path))) {
			fprintf(stderr, "%s: path too long\n", argv[0]);
			rc = SYSERR;
			continue;
		}

		if (fl_is_dir(path)) {
			if (!recursive) {
				fprintf(stderr,
					"%s: %s: is a directory (use -r)\n",
					argv[0], path);
				rc = SYSERR;
				continue;
			}
			if (fs_remove_tree(path) != OK) {
				fprintf(stderr, "%s: %s: could not remove\n",
					argv[0], path);
				rc = SYSERR;
			}
		} else {
			if (!fs_exists(path)) {
				if (!force) {
					fprintf(stderr,
						"%s: %s: no such file\n",
						argv[0], path);
					rc = SYSERR;
				}
				continue;
			}
			if (fl_remove(path) != 0) {
				fprintf(stderr, "%s: %s: could not remove\n",
					argv[0], path);
				rc = SYSERR;
			}
		}
	}

	if (nfiles == 0) {
		fprintf(stderr, "%s: missing operand\n", argv[0]);
		return SYSERR;
	}

	return rc;
}
REGISTER_CMD(rm, cmd_rm, "rm [-r] [-f] file...");

static int mkdir_p(const char *path)
{
	char tmp[FS_PATH_MAX];
	char *p;
	size_t len = strlen(path);

	if (len == 0 || len >= sizeof(tmp))
		return SYSERR;

	strcpy(tmp, path);

	for (p = tmp + 1; ; p++) {
		if (*p == '/' || *p == '\0') {
			char saved = *p;

			*p = '\0';
			if (tmp[1] != '\0' && !fl_is_dir(tmp)) {
				if (fl_createdirectory(tmp) != 1 &&
				    !fl_is_dir(tmp)) {
					*p = saved;
					return SYSERR;
				}
			}
			*p = saved;

			if (saved == '\0')
				break;
		}
	}

	return OK;
}

static int cmd_mkdir(int argc, char **argv)
{
	bool parents = FALSE;
	char path[FS_PATH_MAX];
	int i;
	int rc = OK;
	int ndirs = 0;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s [-p] DIR...\n\n", argv[0]);
		printf("Description:\n");
		printf("\tCreates each directory DIR.\n");
		printf("Options:\n");
		printf("\t-p\tcreate parent directories as needed\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	if (argc < 2) {
		fprintf(stderr, "%s: missing operand\n", argv[0]);
		fprintf(stderr, "Try '%s --help' for more information\n",
			argv[0]);
		return SYSERR;
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	for (i = 1; i < argc; i++) {
		if (argv[i][0] == '-' && argv[i][1] != '\0' &&
		    strcmp(argv[i], "--") != 0) {
			int k;
			for (k = 1; argv[i][k] != '\0'; k++) {
				if (argv[i][k] == 'p')
					parents = TRUE;
				else {
					fprintf(stderr, "%s: invalid option '%s'\n",
						argv[0], argv[i]);
					rc = SYSERR;
				}
			}
			continue;
		}

		ndirs++;

		if (!fs_resolve(argv[i], path, sizeof(path))) {
			fprintf(stderr, "%s: path too long\n", argv[0]);
			rc = SYSERR;
			continue;
		}

		if (parents) {
			if (mkdir_p(path) != OK) {
				fprintf(stderr, "%s: %s: could not create\n",
					argv[0], path);
				rc = SYSERR;
			}
			continue;
		}

		if (fs_exists(path)) {
			fprintf(stderr, "%s: %s: already exists\n",
				argv[0], path);
			rc = SYSERR;
			continue;
		}

		if (fl_createdirectory(path) != 1) {
			fprintf(stderr, "%s: %s: could not create\n",
				argv[0], path);
			rc = SYSERR;
		}
	}

	if (ndirs == 0) {
		fprintf(stderr, "%s: missing operand\n", argv[0]);
		return SYSERR;
	}

	return rc;
}
REGISTER_CMD(mkdir, cmd_mkdir, "mkdir [-p] dir...");

static int cmd_rmdir(int argc, char **argv)
{
	char path[FS_PATH_MAX];
	int i;
	int rc = OK;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s DIR...\n\n", argv[0]);
		printf("Description:\n");
		printf("\tRemoves each empty directory DIR.\n");
		printf("Options:\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	if (argc < 2) {
		fprintf(stderr, "%s: missing operand\n", argv[0]);
		fprintf(stderr, "Try '%s --help' for more information\n",
			argv[0]);
		return SYSERR;
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	for (i = 1; i < argc; i++) {
		if (!fs_resolve(argv[i], path, sizeof(path))) {
			fprintf(stderr, "%s: path too long\n", argv[0]);
			rc = SYSERR;
			continue;
		}

		if (!fl_is_dir(path)) {
			fprintf(stderr, "%s: %s: not a directory\n",
				argv[0], path);
			rc = SYSERR;
			continue;
		}

		if (fl_removedirectory(path) != 0) {
			fprintf(stderr, "%s: %s: directory not empty or busy\n",
				argv[0], path);
			rc = SYSERR;
		}
	}

	return rc;
}
REGISTER_CMD(rmdir, cmd_rmdir, "rmdir dir...");

static bool cp_join(const char *dir, const char *src, char *out, size_t outsz)
{
	const char *base = fs_basename(src);
	size_t dl = strlen(dir);
	size_t bl = strlen(base);

	if (dl + 1 + bl + 1 > outsz)
		return FALSE;

	strcpy(out, dir);
	if (dl > 0 && dir[dl - 1] != '/')
		strcat(out, "/");
	strcat(out, base);
	return TRUE;
}

static int cmd_cp(int argc, char **argv)
{
	bool recursive = FALSE;
	char *pos[CP_MAX_ARGS];
	int npos = 0;
	char dst[FS_PATH_MAX];
	int i;
	int rc = OK;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s [-r] SRC... DST\n\n", argv[0]);
		printf("Description:\n");
		printf("\tCopies SRC to DST (DST is overwritten).  If DST is a\n");
		printf("\tdirectory, each SRC is copied into it.\n");
		printf("Options:\n");
		printf("\t-r\trecurse into directories\n");
		printf("\t-f\tignore (accepted for compatibility)\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	for (i = 1; i < argc; i++) {
		if (argv[i][0] == '-' && argv[i][1] != '\0' &&
		    strcmp(argv[i], "--") != 0) {
			int k;
			for (k = 1; argv[i][k] != '\0'; k++) {
				if (argv[i][k] == 'r' || argv[i][k] == 'R')
					recursive = TRUE;
				else if (argv[i][k] == 'f')
					;
				else {
					fprintf(stderr, "%s: invalid option '%s'\n",
						argv[0], argv[i]);
					return SYSERR;
				}
			}
		} else if (npos < CP_MAX_ARGS) {
			pos[npos++] = argv[i];
		}
	}

	if (npos < 2) {
		fprintf(stderr, "%s: expected SRC... DST\n", argv[0]);
		fprintf(stderr, "Try '%s --help' for more information\n",
			argv[0]);
		return SYSERR;
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	if (!fs_resolve(pos[npos - 1], dst, sizeof(dst))) {
		fprintf(stderr, "%s: path too long\n", argv[0]);
		return SYSERR;
	}

	if (npos > 2 && !fl_is_dir(dst)) {
		fprintf(stderr, "%s: %s: not a directory\n", argv[0], dst);
		return SYSERR;
	}

	for (i = 0; i < npos - 1; i++) {
		char src[FS_PATH_MAX];
		char target[FS_PATH_MAX];

		if (!fs_resolve(pos[i], src, sizeof(src))) {
			fprintf(stderr, "%s: path too long\n", argv[0]);
			rc = SYSERR;
			continue;
		}

		if (!fs_exists(src)) {
			fprintf(stderr, "%s: %s: no such file\n",
				argv[0], src);
			rc = SYSERR;
			continue;
		}

		if (fl_is_dir(src) && !recursive) {
			fprintf(stderr,
				"%s: %s: is a directory (use -r)\n",
				argv[0], src);
			rc = SYSERR;
			continue;
		}

		if (fl_is_dir(dst)) {
			if (!cp_join(dst, src, target, sizeof(target))) {
				fprintf(stderr, "%s: path too long\n",
					argv[0]);
				rc = SYSERR;
				continue;
			}
		} else {
			strcpy(target, dst);
		}

		if (fs_copy_tree(src, target) != OK) {
			fprintf(stderr, "%s: copy failed\n", argv[0]);
			rc = SYSERR;
		}
	}

	return rc;
}
REGISTER_CMD(cp, cmd_cp, "cp [-r] src... dst");

static bool mv_join(const char *dir, const char *src, char *out, size_t outsz)
{
	const char *base = fs_basename(src);
	size_t dl = strlen(dir);
	size_t bl = strlen(base);

	if (dl + 1 + bl + 1 > outsz)
		return FALSE;

	strcpy(out, dir);
	if (dl > 0 && dir[dl - 1] != '/')
		strcat(out, "/");
	strcat(out, base);
	return TRUE;
}

static int cmd_mv(int argc, char **argv)
{
	bool force = FALSE;
	char *pos[MV_MAX_ARGS];
	int npos = 0;
	char dst[FS_PATH_MAX];
	int i;
	int rc = OK;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s [-f] SRC... DST\n\n", argv[0]);
		printf("Description:\n");
		printf("\tMoves SRC to DST (copy + delete).  If DST is a directory,\n");
		printf("\teach SRC is moved into it.  DST is overwritten.\n");
		printf("Options:\n");
		printf("\t-f\tdo not prompt before overwriting\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	for (i = 1; i < argc; i++) {
		if (argv[i][0] == '-' && argv[i][1] != '\0' &&
		    strcmp(argv[i], "--") != 0) {
			int k;
			for (k = 1; argv[i][k] != '\0'; k++) {
				if (argv[i][k] == 'f')
					force = TRUE;
				else {
					fprintf(stderr, "%s: invalid option '%s'\n",
						argv[0], argv[i]);
					return SYSERR;
				}
			}
		} else if (npos < MV_MAX_ARGS) {
			pos[npos++] = argv[i];
		}
	}

	if (npos < 2) {
		fprintf(stderr, "%s: expected SRC... DST\n", argv[0]);
		fprintf(stderr, "Try '%s --help' for more information\n",
			argv[0]);
		return SYSERR;
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	if (!fs_resolve(pos[npos - 1], dst, sizeof(dst))) {
		fprintf(stderr, "%s: path too long\n", argv[0]);
		return SYSERR;
	}

	if (npos > 2 && !fl_is_dir(dst)) {
		fprintf(stderr, "%s: %s: not a directory\n", argv[0], dst);
		return SYSERR;
	}

	for (i = 0; i < npos - 1; i++) {
		char src[FS_PATH_MAX];
		char target[FS_PATH_MAX];
		size_t slen;

		if (!fs_resolve(pos[i], src, sizeof(src))) {
			fprintf(stderr, "%s: path too long\n", argv[0]);
			rc = SYSERR;
			continue;
		}

		if (!fs_exists(src)) {
			fprintf(stderr, "%s: %s: no such file\n",
				argv[0], src);
			rc = SYSERR;
			continue;
		}

		if (fl_is_dir(dst)) {
			if (!mv_join(dst, src, target, sizeof(target))) {
				fprintf(stderr, "%s: path too long\n",
					argv[0]);
				rc = SYSERR;
				continue;
			}
		} else {
			strcpy(target, dst);
		}

		slen = strlen(src);
		if (fl_is_dir(src) && strncmp(target, src, slen) == 0 &&
		    target[slen] == '/') {
			fprintf(stderr, "%s: %s: cannot move into itself\n",
				argv[0], src);
			rc = SYSERR;
			continue;
		}

		if (fs_exists(target)) {
			if (fl_is_dir(target)) {
				fprintf(stderr, "%s: %s: is a directory\n",
					argv[0], target);
				rc = SYSERR;
				continue;
			}
			if (fl_remove(target) != 0 && !force) {
				fprintf(stderr, "%s: %s: cannot overwrite\n",
					argv[0], target);
				rc = SYSERR;
				continue;
			}
		}

		if (fs_copy_tree(src, target) != OK) {
			fprintf(stderr, "%s: move failed\n", argv[0]);
			rc = SYSERR;
			continue;
		}

		if (fs_remove_tree(src) != OK) {
			fprintf(stderr,
				"%s: %s: copied but could not remove source\n",
				argv[0], src);
			rc = SYSERR;
		}
	}

	return rc;
}
REGISTER_CMD(mv, cmd_mv, "mv [-f] src... dst");

static int cmd_stat(int argc, char **argv)
{
	char path[FS_PATH_MAX];
	FL_FILE *fp;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s PATH\n\n", argv[0]);
		printf("Description:\n");
		printf("\tShows information about the file or directory PATH.\n");
		printf("Options:\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	if (argc != 2) {
		fprintf(stderr, "%s: expected one PATH\n", argv[0]);
		fprintf(stderr, "Try '%s --help' for more information\n",
			argv[0]);
		return SYSERR;
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	if (!fs_resolve(argv[1], path, sizeof(path))) {
		fprintf(stderr, "%s: path too long\n", argv[0]);
		return SYSERR;
	}

	if (fl_is_dir(path)) {
		printf("path : %s\n", path);
		printf("type : directory\n");
		return OK;
	}

	fp = (FL_FILE *)fl_fopen(path, "r");
	if (fp == NULL) {
		fprintf(stderr, "%s: %s: no such file\n", argv[0], path);
		return SYSERR;
	}

	printf("path    : %s\n", path);
	printf("type    : file\n");
	printf("name    : %s\n", fp->filename);
	printf("size    : %lu byte(s)\n", (unsigned long)fp->filelength);
	printf("cluster : %lu\n", (unsigned long)fp->startcluster);

	fl_fclose(fp);
	return OK;
}
REGISTER_CMD(stat, cmd_stat, "stat path");

#define DF_SCAN_RUN	128U

static void df_human(unsigned long kib)
{
	if (kib >= 1048576UL) {
		printf("%lu.%lu GiB", kib / 1048576UL,
		       (kib % 1048576UL) / 104857UL);
	} else if (kib >= 1024UL) {
		printf("%lu.%lu MiB", kib / 1024UL, (kib % 1024UL) / 102UL);
	} else {
		printf("%lu KiB", kib);
	}
}

static int cmd_df(int argc, char **argv)
{
	struct fatfs *fs;
	uint32_t free_clusters;
	uint32_t total_clusters;
	unsigned long spc;
	unsigned long total_kib;
	unsigned long free_sectors;
	unsigned long free_kib;
	unsigned int t0;
	uint8_t *scanBuf;
	bool human = FALSE;
	int i;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s [-h]\n\n", argv[0]);
		printf("Description:\n");
		printf("\tReports total/free space on the FAT volume.\n");
		printf("Options:\n");
		printf("\t-h\thuman-readable sizes (GiB/MiB/KiB)\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-h") == 0) {
			human = TRUE;
		} else {
			fprintf(stderr, "%s: invalid argument '%s'\n",
				argv[0], argv[i]);
			return SYSERR;
		}
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	fs = fl_get_fs();
	if (fs == NULL) {
		fprintf(stderr, "%s: filesystem not available\n", argv[0]);
		return SYSERR;
	}

	spc = (unsigned long)fs->sectors_per_cluster;

	total_clusters = (sd_capacity_blocks() > fs->cluster_begin_lba)
		? (uint32_t)((sd_capacity_blocks() - fs->cluster_begin_lba) / spc)
		: 0;

	printf("Volume : FAT32 on microSD (SDMMC slot 0)\n");
	printf("Cluster: %lu byte(s)\n", spc * 512UL);

	scanBuf = (uint8_t *)psrammalloc(DF_SCAN_RUN * FAT_SECTOR_SIZE);
	if (scanBuf == NULL) {
		fprintf(stderr, "%s: no %u-byte buffer in PSRAM\n", argv[0],
			(unsigned)(DF_SCAN_RUN * FAT_SECTOR_SIZE));
		return SYSERR;
	}

	printf("Scanning: FAT, %u sectors per read ... ", DF_SCAN_RUN);
	t0 = systick;
	free_clusters = fatfs_count_free_clusters(fs, total_clusters + 2,
						  scanBuf, DF_SCAN_RUN);
	printf("%lu s\n", (unsigned long)((systick - t0) /
					  (sysfreq ? sysfreq : 1)));
	psramfree(scanBuf);

	free_sectors = (unsigned long)free_clusters * spc;
	total_kib = (unsigned long)total_clusters * spc / 2UL;
	free_kib = free_sectors / 2UL;

	if (human) {
		printf("Total  : ");
		df_human(total_kib);
		printf("\n");
		printf("Free   : ");
		df_human(free_kib);
		printf(" (%lu cluster(s))\n", (unsigned long)free_clusters);
		printf("Used   : ");
		df_human(total_kib > free_kib ? total_kib - free_kib : 0UL);
		printf("\n");
	} else {
		printf("Total  : %lu KiB\n", total_kib);
		printf("Free   : %lu KiB (%lu cluster(s))\n",
		       free_kib, (unsigned long)free_clusters);
		printf("Used   : %lu KiB\n",
		       (total_kib > free_kib) ? total_kib - free_kib : 0UL);
	}

	return OK;
}
REGISTER_CMD(df, cmd_df, "df [-h]");

static int cmd_head(int argc, char **argv)
{
	long n = 10;
	bool bytes = FALSE;
	const char *arg = NULL;
	char path[FS_PATH_MAX];
	void *f;
	int c;
	long done = 0;
	long lines = 0;
	int i;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s [-n N | -c N | -N] FILE\n\n", argv[0]);
		printf("Description:\n");
		printf("\tPrints the first N lines (default N=10) of FILE.\n");
		printf("Options:\n");
		printf("\t-n N\tprint the first N lines\n");
		printf("\t-c N\tprint the first N bytes\n");
		printf("\t-N\tprint the first N lines (shorthand)\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	for (i = 1; i < argc; i++) {
		const char *a = argv[i];

		if (a[0] == '-' && a[1] != '\0') {
			if (a[1] == 'n' || a[1] == 'c') {
				bytes = (a[1] == 'c');
				if (a[2] != '\0') {
					n = atoi(a + 2);
				} else if (i + 1 < argc) {
					n = atoi(argv[++i]);
				} else {
					fprintf(stderr,
						"%s: option -%c needs an argument\n",
						argv[0], a[1]);
					return SYSERR;
				}
			} else {
				int k;
				for (k = 1; a[k] != '\0' &&
					    a[k] >= '0' && a[k] <= '9'; k++)
					;
				if (a[k] != '\0') {
					fprintf(stderr,
						"%s: invalid option '%s'\n",
						argv[0], a);
					return SYSERR;
				}
				n = atoi(a + 1);
			}
		} else if (arg == NULL) {
			arg = a;
		} else {
			fprintf(stderr, "%s: too many arguments\n", argv[0]);
			return SYSERR;
		}
	}

	if (arg == NULL || n < 0) {
		fprintf(stderr, "%s: invalid arguments\n", argv[0]);
		return SYSERR;
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	if (!fs_resolve(arg, path, sizeof(path))) {
		fprintf(stderr, "%s: path too long\n", argv[0]);
		return SYSERR;
	}

	f = fl_fopen(path, "r");
	if (f == NULL) {
		fprintf(stderr, "%s: %s: cannot open\n", argv[0], path);
		return SYSERR;
	}

	if (bytes) {
		while (done < n && (c = fl_fgetc(f)) >= 0) {
			putchar(c);
			done++;
		}
	} else {
		while ((c = fl_fgetc(f)) >= 0) {
			putchar(c);
			if (c == '\n' && ++lines >= n)
				break;
		}
	}

	fl_fclose(f);
	return OK;
}
REGISTER_CMD(head, cmd_head, "head [-n lines] file");

static int cmd_tail(int argc, char **argv)
{
	long n = 10;
	bool bytes = FALSE;
	const char *arg = NULL;
	char path[FS_PATH_MAX];
	void *f;
	char *buf;
	long len;
	unsigned long total = 0;
	unsigned long skip;
	long i;
	int j;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s [-n N | -c N | -N] FILE\n\n", argv[0]);
		printf("Description:\n");
		printf("\tPrints the last N lines (default N=10) of FILE.\n");
		printf("Options:\n");
		printf("\t-n N\tprint the last N lines\n");
		printf("\t-c N\tprint the last N bytes\n");
		printf("\t-N\tprint the last N lines (shorthand)\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	for (j = 1; j < argc; j++) {
		const char *a = argv[j];

		if (a[0] == '-' && a[1] != '\0') {
			if (a[1] == 'n' || a[1] == 'c') {
				bytes = (a[1] == 'c');
				if (a[2] != '\0') {
					n = atoi(a + 2);
				} else if (j + 1 < argc) {
					n = atoi(argv[++j]);
				} else {
					fprintf(stderr,
						"%s: option -%c needs an argument\n",
						argv[0], a[1]);
					return SYSERR;
				}
			} else {
				int k;
				for (k = 1; a[k] != '\0' &&
					    a[k] >= '0' && a[k] <= '9'; k++)
					;
				if (a[k] != '\0') {
					fprintf(stderr,
						"%s: invalid option '%s'\n",
						argv[0], a);
					return SYSERR;
				}
				n = atoi(a + 1);
			}
		} else if (arg == NULL) {
			arg = a;
		} else {
			fprintf(stderr, "%s: too many arguments\n", argv[0]);
			return SYSERR;
		}
	}

	if (arg == NULL || n < 0) {
		fprintf(stderr, "%s: invalid arguments\n", argv[0]);
		return SYSERR;
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	if (!fs_resolve(arg, path, sizeof(path))) {
		fprintf(stderr, "%s: path too long\n", argv[0]);
		return SYSERR;
	}

	f = fl_fopen(path, "r");
	if (f == NULL) {
		fprintf(stderr, "%s: %s: cannot open\n", argv[0], path);
		return SYSERR;
	}

	fl_fseek(f, 0, SEEK_END);
	len = fl_ftell(f);
	fl_fseek(f, 0, SEEK_SET);

	if (len <= 0) {
		fl_fclose(f);
		return OK;
	}

	buf = (char *)psrammalloc((size_t)len + 1);
	if (buf == NULL) {
		fl_fclose(f);
		fprintf(stderr, "%s: out of memory (%ld bytes)\n",
			argv[0], len);
		return SYSERR;
	}

	len = fl_fread(buf, 1, (int)len, f);
	fl_fclose(f);
	if (len < 0) {
		psramfree(buf);
		fprintf(stderr, "%s: read error\n", argv[0]);
		return SYSERR;
	}
	buf[len] = '\0';

	if (bytes) {
		for (i = (len > n) ? len - n : 0; i < len; i++)
			putchar(buf[i]);
		psramfree(buf);
		return OK;
	}

	for (i = 0; i < len; i++) {
		if (buf[i] == '\n')
			total++;
	}
	if (len > 0 && buf[len - 1] != '\n')
		total++;

	skip = (total > (unsigned long)n) ? total - (unsigned long)n : 0;
	i = 0;
	while (skip > 0 && i < len) {
		if (buf[i] == '\n')
			skip--;
		i++;
	}

	while (i < len) {
		putchar(buf[i]);
		i++;
	}

	psramfree(buf);
	return OK;
}
REGISTER_CMD(tail, cmd_tail, "tail [-n lines] file");

static int cmd_hexdump(int argc, char **argv)
{
	char path[FS_PATH_MAX];
	void *f;
	unsigned char *buf;
	long len;
	long i;
	int j;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s FILE\n\n", argv[0]);
		printf("Description:\n");
		printf("\tWrites a canonical hex dump of FILE.\n");
		printf("Options:\n");
		printf("\t--help\tdisplay this help and exit\n");
		return OK;
	}

	if (argc != 2) {
		fprintf(stderr, "%s: expected one FILE\n", argv[0]);
		fprintf(stderr, "Try '%s --help' for more information\n",
			argv[0]);
		return SYSERR;
	}

	if (!fs_mounted()) {
		fprintf(stderr, "%s: no FAT volume mounted\n", argv[0]);
		return SYSERR;
	}

	if (!fs_resolve(argv[1], path, sizeof(path))) {
		fprintf(stderr, "%s: path too long\n", argv[0]);
		return SYSERR;
	}

	if (fl_is_dir(path)) {
		fprintf(stderr, "%s: %s: is a directory\n", argv[0], path);
		return SYSERR;
	}

	f = fl_fopen(path, "r");
	if (f == NULL) {
		fprintf(stderr, "%s: %s: cannot open\n", argv[0], path);
		return SYSERR;
	}

	fl_fseek(f, 0, SEEK_END);
	len = fl_ftell(f);
	fl_fseek(f, 0, SEEK_SET);

	if (len <= 0) {
		fl_fclose(f);
		return OK;
	}

	buf = (unsigned char *)psrammalloc((size_t)len);
	if (buf == NULL) {
		fl_fclose(f);
		fprintf(stderr, "%s: out of memory (%ld bytes)\n",
			argv[0], len);
		return SYSERR;
	}

	len = fl_fread(buf, 1, (int)len, f);
	fl_fclose(f);
	if (len < 0) {
		psramfree(buf);
		fprintf(stderr, "%s: read error\n", argv[0]);
		return SYSERR;
	}

	for (i = 0; i < len; i += 16) {
		printf("%08lx  ", (unsigned long)i);
		for (j = 0; j < 16; j++) {
			if (i + j < len)
				printf("%02x ", buf[i + j]);
			else
				printf("   ");
		}
		printf(" |");
		for (j = 0; j < 16 && i + j < len; j++) {
			unsigned char c = buf[i + j];
			putchar(isprint(c) ? c : '.');
		}
		printf("|\n");
	}

	psramfree(buf);
	return OK;
}
REGISTER_CMD(hexdump, cmd_hexdump, "hexdump file");

static int cmd_echo(int argc, char **argv)
{
	int i = 1, newline = 1;

	if (argc > 1 && strcmp(argv[1], "-n") == 0) {
		newline = 0;
		i = 2;
	}
	for (; i < argc; i++) {
		if (i > 1 + (newline ? 0 : 1))
			putchar(' ');
		puts(argv[i]);
	}
	if (newline)
		putchar('\n');
	return OK;
}
REGISTER_CMD(echo, cmd_echo, "echo [-n] text...");

static int cmd_clear(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	puts("\033[2J\033[H");
	return OK;
}
REGISTER_CMD(clear, cmd_clear, "clear screen");
