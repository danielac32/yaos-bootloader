#include <foundation.h>
#include "shell.h"
#include "fsutil.h"
#include "fat_filelib.h"

#include <string.h>
#include <drivers/fat.h>
#include <drivers/sdblock.h>

static int cmd_fat(int argc, char **argv)
{
	if (argc > 1 && strcmp(argv[1], "info") == 0) {
		printf("sd present=%d hc=%d blocks=%u width=%d\n",
		       sd_present ? 1 : 0, sd_hc ? 1 : 0,
		       (unsigned int)sd_blocks, sd_width);
		printf("fat mounted=%d\n", fatMounted() ? 1 : 0);
		return OK;
	}

	if (argc > 1 && strcmp(argv[1], "ls") == 0) {
		const char *path = (argc > 2) ? argv[2] : "/";
		FL_DIR dir;
		fl_dirent ent;
		int n = 0;

		if (!fs_mounted()) {
			printf("fat: no FAT volume mounted\n");
			return SYSERR;
		}
		if (fl_opendir(path, &dir) == NULL) {
			printf("fat: cannot open %s\n", path);
			return SYSERR;
		}
		while (fl_readdir(&dir, &ent) == 0) {
			printf("  [%d] %s %u %s\n", n++,
			       ent.is_dir ? "d" : "-",
			       (unsigned int)ent.size, ent.filename);
		}
		fl_closedir(&dir);
		printf("total=%d\n", n);
		return OK;
	}

	if (argc > 2 && strcmp(argv[1], "cat") == 0) {
		void *f;
		int c;

		if (!fs_mounted()) {
			printf("fat: no FAT volume mounted\n");
			return SYSERR;
		}
		f = fl_fopen(argv[2], "r");
		if (f == NULL) {
			printf("fat: cannot open %s\n", argv[2]);
			return SYSERR;
		}
		while ((c = fl_fgetc(f)) >= 0)
			putchar(c);
		fl_fclose(f);
		return OK;
	}

	if (argc > 3 && strcmp(argv[1], "write") == 0) {
		void *f;
		int n;

		if (!fs_mounted()) {
			printf("fat: no FAT volume mounted\n");
			return SYSERR;
		}
		f = fl_fopen(argv[2], "w");
		if (f == NULL) {
			printf("fat: cannot create %s\n", argv[2]);
			return SYSERR;
		}
		n = fl_fwrite(argv[3], 1, strlen(argv[3]), f);
		fl_fclose(f);
		printf("wrote %d\n", n);
		return OK;
	}

	if (argc > 2 && strcmp(argv[1], "rm") == 0) {
		int rc;

		if (!fs_mounted()) {
			printf("fat: no FAT volume mounted\n");
			return SYSERR;
		}
		rc = fl_is_dir(argv[2])
			? fl_removedirectory(argv[2])
			: fl_remove(argv[2]);
		printf("rm rc=%d\n", rc);
		return rc ? SYSERR : OK;
	}

	if (argc > 2 && strcmp(argv[1], "mkdir") == 0) {
		int rc;

		if (!fs_mounted()) {
			printf("fat: no FAT volume mounted\n");
			return SYSERR;
		}
		rc = fl_createdirectory(argv[2]);
		printf("mkdir rc=%d\n", rc);
		return (rc == 1) ? OK : SYSERR;
	}

	if (argc > 4 && strcmp(argv[1], "join") == 0) {
		/* join <dest> <prefix> <count>  (names: prefix+aa,prefix+ab,...) */
		void *in, *out;
		char buf[512];
		char name[64];
		int n, total = 0, i, count = atoi(argv[4]);
		int plen;

		if (!fs_mounted()) {
			printf("fat: no FAT volume mounted\n");
			return SYSERR;
		}
		out = fl_fopen(argv[2], "w");
		if (out == NULL) { printf("fat: cannot create %s\n", argv[2]); return SYSERR; }
		plen = strlen(argv[3]);
		if (plen > (int)sizeof(name) - 3) plen = (int)sizeof(name) - 3;
		memcpy(name, argv[3], plen);
		for (i = 0; i < count; i++) {
			name[plen] = 'a' + (i/26);
			name[plen+1] = 'a' + (i%26);
			name[plen+2] = '\0';
			in = fl_fopen(name, "r");
			if (in == NULL) { fl_fclose(out); printf("fat: cannot open %s\n", name); return SYSERR; }
			while ((n = fl_fread(buf, 1, sizeof(buf), in)) > 0) {
				if (fl_fwrite(buf, 1, n, out) != n) { fl_fclose(in); fl_fclose(out); printf("fat: write error\n"); return SYSERR; }
				total += n;
			}
			fl_fclose(in);
		}
		fl_fclose(out);
		printf("joined %d bytes from %d chunks\n", total, count);
		return OK;
	}

	if (argc > 1 && strcmp(argv[1], "defaults") == 0) {
		char wifi[48];
		char screen[8];
		void *f;
		int n;

		strcpy(wifi, "PhMNet_2;TofMagSim47\n");
		strcpy(screen, "5\n");

		if (!fs_mounted()) {
			printf("fat: no FAT volume mounted\n");
			return SYSERR;
		}
		f = fl_fopen("/wifi.txt", "w");
		if (f == NULL) { printf("fat: cannot create /wifi.txt\n"); return SYSERR; }
		n = fl_fwrite(wifi, 1, strlen(wifi), f);
		fl_fclose(f);
		printf("wifi.txt wrote %d\n", n);
		f = fl_fopen("/screen.txt", "w");
		if (f == NULL) { printf("fat: cannot create /screen.txt\n"); return SYSERR; }
		n = fl_fwrite(screen, 1, strlen(screen), f);
		fl_fclose(f);
		printf("screen.txt wrote %d\n", n);
		return OK;
	}

	if (!fatMounted()) {
		int rc = fatInit();
		printf("fatInit rc=%d mounted=%d\n", rc,
		       fatMounted() ? 1 : 0);
	} else {
		printf("fat already mounted\n");
	}

	return fatMounted() ? OK : SYSERR;
}
REGISTER_CMD(fat, cmd_fat, "init FAT on SD / fat [info|ls|cat|write|rm|mkdir]");
