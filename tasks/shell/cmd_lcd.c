#include <foundation.h>
#include "shell.h"

#include <string.h>
#include <stdlib.h>
#include <fs/fs.h>
#include <kernel/syscall.h>
#include <drivers/lcd.h>

struct colorname {
	const char *name;
	uint16_t rgb;
};

static const struct colorname colors[] = {
	{ "black", C_BLACK },
	{ "white", C_WHITE },
	{ "red", C_RED },
	{ "green", C_GREEN },
	{ "blue", C_BLUE },
	{ "yellow", C_YELLOW },
	{ "cyan", C_CYAN },
	{ "magenta", C_MAGENTA },
	{ "gray", C_GRAY },
	{ "darkblue", C_DARKBLUE },
};

static int colorlookup(const char *s, uint16_t *out)
{
	unsigned int i;

	for (i = 0; i < sizeof(colors) / sizeof(colors[0]); i++) {
		if (strcmp(s, colors[i].name) == 0) {
			*out = colors[i].rgb;
			return 0;
		}
	}

	return -1;
}

static int cmd_lcd(int argc, char **argv)
{
	int fd, rc = 0;

	if (argc >= 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: lcd [demo | fill <color> | rect <x> <y> <w> <h> <color>\n");
		printf("           | text <x> <y> <fg> <bg> <words...>\n");
		printf("           | rot <0|2|4|6> | bl on|off | speed [n] | clock [hz]\n\n");
		printf("Description:\n");
		printf("\tDraw on the ST7796 panel through /dev/lcd0.\n");
		printf("\tWith no argument (or 'demo'), draws the bring-up pattern.\n");
		printf("\tColors: black white red green blue yellow cyan magenta gray darkblue\n");
		return 0;
	}

	fd = open("/dev/lcd0", O_RDWR);
	if (fd < 0) {
		fprintf(stderr, "%s: /dev/lcd0 is not mounted\n", argv[0]);
		return -1;
	}

	if (argc == 1 || strcmp(argv[1], "demo") == 0) {
		rc = ioctl(fd, LCD_CTRL_DEMO, NULL);
		goto out;
	}

	if (strcmp(argv[1], "fill") == 0) {
		uint16_t rgb;

		if (argc != 3 || colorlookup(argv[2], &rgb) < 0) {
			fprintf(stderr, "%s: usage: lcd fill <color>\n", argv[0]);
			rc = -1;
			goto out;
		}
		rc = ioctl(fd, LCD_CTRL_FILL, &rgb);
		goto out;
	}

	if (strcmp(argv[1], "rect") == 0) {
		struct lcd_rect rect;

		if (argc != 7 || colorlookup(argv[6], &rect.color) < 0) {
			fprintf(stderr, "%s: usage: lcd rect <x> <y> <w> <h> <color>\n",
				argv[0]);
			rc = -1;
			goto out;
		}
		rect.x = atoi(argv[2]);
		rect.y = atoi(argv[3]);
		rect.w = atoi(argv[4]);
		rect.h = atoi(argv[5]);
		rc = ioctl(fd, LCD_CTRL_RECT, &rect);
		goto out;
	}

	if (strcmp(argv[1], "text") == 0) {
		struct lcd_text text;
		char line[80];
		char *p = line;
		int i;

		if (argc < 7) {
			fprintf(stderr,
				"%s: usage: lcd text <x> <y> <fg> <bg> <words...>\n",
				argv[0]);
			rc = -1;
			goto out;
		}
		text.x = atoi(argv[2]);
		text.y = atoi(argv[3]);
		if (colorlookup(argv[4], &text.fg) < 0 ||
		    colorlookup(argv[5], &text.bg) < 0) {
			fprintf(stderr, "%s: unknown color\n", argv[0]);
			rc = -1;
			goto out;
		}

		for (i = 6; i < argc; i++) {
			size_t len = strlen(argv[i]);

			if ((size_t)(p - line) + len + 1 >= sizeof(line))
				break;
			if (i > 6)
				*p++ = ' ';
			memcpy(p, argv[i], len);
			p += len;
		}
		*p = '\0';
		text.s = line;
		rc = ioctl(fd, LCD_CTRL_TEXT, &text);
		goto out;
	}

	if (strcmp(argv[1], "rot") == 0) {
		int rot;

		if (argc != 3) {
			fprintf(stderr, "%s: usage: lcd rot <0|2|4|6>\n", argv[0]);
			rc = -1;
			goto out;
		}
		rot = atoi(argv[2]);
		rc = ioctl(fd, LCD_CTRL_ORIENT, &rot);
		if (rc == 0)
			printf("lcd: now at rotation %d; redraw to fit\n", rot);
		else
			fprintf(stderr, "%s: rotation invalida\n", argv[0]);
		goto out;
	}

	if (strcmp(argv[1], "bl") == 0) {
		int on;

		if (argc != 3 || (strcmp(argv[2], "on") &&
				  strcmp(argv[2], "off"))) {
			fprintf(stderr, "%s: usage: lcd bl on|off\n", argv[0]);
			rc = -1;
			goto out;
		}
		on = strcmp(argv[2], "on") == 0;
		rc = ioctl(fd, LCD_CTRL_BACKLIGHT, &on);
		goto out;
	}

	if (strcmp(argv[1], "speed") == 0) {
		int iters = (argc >= 3) ? atoi(argv[2]) : 10;
		int ms;

		ms = ioctl(fd, LCD_CTRL_SPEED, &iters);
		if (ms < 0) {
			fprintf(stderr, "%s: no se pudo medir el panel\n", argv[0]);
			rc = -1;
		} else {
			printf("lcd: %d ms/frame\n", ms);
		}
		goto out;
	}

	if (strcmp(argv[1], "clock") == 0) {
		uint32_t hz = 0;

		if (argc >= 3) {
			unsigned long v;

			if (sscanf(argv[2], "%lu", &v) != 1) {
				fprintf(stderr, "%s: frecuencia invalida\n",
					argv[0]);
				rc = -1;
				goto out;
			}
			hz = (uint32_t)v;
		}
		rc = ioctl(fd, LCD_CTRL_CLOCK, &hz);
		goto out;
	}

	fprintf(stderr, "%s: subcomando desconocido '%s'\n", argv[0], argv[1]);
	fprintf(stderr, "Prueba '%s --help'\n", argv[0]);
	rc = -1;

out:
	close(fd);
	return rc;
}
REGISTER_CMD(lcd, cmd_lcd, "draw on the ST7796 panel via /dev/lcd0");
