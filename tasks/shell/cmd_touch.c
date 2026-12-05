#include <foundation.h>
#include "shell.h"

#include <string.h>
#include <board.h>
#include <fs/fs.h>
#include <kernel/syscall.h>
#include <kernel/timer.h>
#include <drivers/touch.h>

static int same_points(const touch_point_t *a, int na,
		       const touch_point_t *b, int nb)
{
	int i;

	if (na != nb)
		return 0;

	for (i = 0; i < na; i++) {
		if (a[i].x != b[i].x || a[i].y != b[i].y ||
		    a[i].id != b[i].id)
			return 0;
	}

	return 1;
}

static int cmd_touchpanel(int argc, char **argv)
{
	touch_point_t pts[TOUCH_MAX_POINTS];
	touch_point_t last[TOUCH_MAX_POINTS];
	unsigned int secs = 60;
	unsigned int polls;
	int lastn = -1;
	int fd, type;
	unsigned int i;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s [SECONDS]\n\n", argv[0]);
		printf("Description:\n");
		printf("\tPoll the FT6336 panel through /dev/touch0 and print\n");
		printf("\tcontacts as they change.  SECONDS defaults to 60.\n");
		return 0;
	}

	if (argc > 2) {
		fprintf(stderr, "%s: demasiados argumentos\n", argv[0]);
		return -1;
	}

	if (argc == 2) {
		if (sscanf(argv[1], "%u", &secs) != 1 || secs == 0 ||
		    secs > 3600) {
			fprintf(stderr, "%s: segundos invalidos\n", argv[0]);
			return -1;
		}
	}

	fd = open("/dev/touch0", O_RDONLY);
	if (fd < 0) {
		fprintf(stderr, "%s: /dev/touch0 no disponible\n", argv[0]);
		return -1;
	}

	type = ioctl(fd, TOUCH_CTRL_TYPE, NULL);
	printf("touch: %s en 0x%02x, %u s\n",
	       type == TOUCH_FT6336 ? "FT6336" : "desconocido",
	       TOUCH_ADDR_FT6336, secs);

	polls = secs * 20U;
	for (i = 0; i < polls; i++) {
		int n = read(fd, pts, TOUCH_MAX_POINTS);

		if (n < 0)
			break;

		if (!same_points(last, lastn, pts, n)) {
			int j;

			if (n == 0) {
				printf("touch: sin contacto\n");
			} else {
				for (j = 0; j < n; j++)
					printf("touch[%d]: x=%u y=%u id=%u\n",
					       j, (unsigned)pts[j].x,
					       (unsigned)pts[j].y,
					       (unsigned)pts[j].id);
			}

			lastn = n;
			memcpy(last, pts, sizeof(last[0]) * (size_t)n);
		}

		msleep(50);
	}

	close(fd);
	return 0;
}
REGISTER_CMD(touchpanel, cmd_touchpanel,
	     "touchpanel [SECONDS] - poll the FT6336 panel");
