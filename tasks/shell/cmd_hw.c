#include <foundation.h>
#include "shell.h"

#include <string.h>
#include <stdlib.h>
#include <fs/fs.h>
#include <kernel/syscall.h>
#include <drivers/gpio.h>

static int cmd_gpio(int argc, char **argv)
{
	struct gpio_req req;
	unsigned int pin;
	int fd, rc = 0;

	if (argc < 3)
		return -1;

	pin = (unsigned int)atoi(argv[2]);
	req.pin = (uint16_t)pin;
	req.flags = 0;
	req.value = 0;

	fd = open("/dev/gpio0", O_RDWR);
	if (fd < 0) {
		fprintf(stderr, "%s: /dev/gpio0 is not mounted\n", argv[0]);
		return -1;
	}

	if (!strcmp(argv[1], "get")) {
		rc = ioctl(fd, GPIO_CTRL_GET, &req);
		if (rc < 0)
			fprintf(stderr, "%s: no se pudo leer gpio%u\n",
				argv[0], pin);
		else
			printf("gpio%u = %d\n", pin, rc);
		rc = (rc < 0) ? -1 : 0;
		goto out;
	}

	if (!strcmp(argv[1], "set") && argc == 4) {
		req.value = atoi(argv[3]);
		if (ioctl(fd, GPIO_CTRL_SET, &req) < 0) {
			fprintf(stderr, "%s: no se pudo escribir gpio%u\n",
				argv[0], pin);
			rc = -1;
		}
		goto out;
	}

	if (!strcmp(argv[1], "mode") && argc == 4) {
		if (!strcmp(argv[3], "in"))
			req.flags = GPIO_MODE_INPUT;
		else if (!strcmp(argv[3], "in-up"))
			req.flags = GPIO_MODE_INPUT | GPIO_CONF_PULLUP;
		else if (!strcmp(argv[3], "in-down"))
			req.flags = GPIO_MODE_INPUT | GPIO_CONF_PULLDOWN;
		else if (!strcmp(argv[3], "out"))
			req.flags = GPIO_MODE_OUTPUT;
		else if (!strcmp(argv[3], "out-od"))
			req.flags = GPIO_MODE_OUTPUT | GPIO_CONF_OPENDRAIN;
		else {
			rc = -1;
			goto out;
		}

		if (ioctl(fd, GPIO_CTRL_MODE, &req) < 0) {
			printf("gpio%u: cannot configure\n", pin);
			rc = 0;
		}
		goto out;
	}

	rc = -1;

out:
	close(fd);
	return rc;
}
REGISTER_CMD(gpio, cmd_gpio, "gpio get|set|mode <pin> [val]");

static int cmd_uartstat(int argc, char **argv)
{
	static const char *names[] = {
		"/dev/uart1", "/dev/uart2", "/dev/uart3", "/dev/uart4",
	};
	unsigned int brr = 0;
	int i, fd;

	(void)argc;
	(void)argv;

	printf("uart   baud\n");
	for (i = 0; i < 4; i++) {
		fd = open(names[i], O_RDONLY);
		if (fd <= 0)
			continue;
		if (ioctl(fd, C_FREQ, &brr) == 0)
			printf("%-6s %u\n", names[i] + 5, brr);
		close(fd);
	}
	return 0;
}
REGISTER_CMD(uartstat, cmd_uartstat, "show UART status");
