#include <foundation.h>
#include "shell.h"

#include <string.h>
#include <stdlib.h>
#include <fs/fs.h>
#include <kernel/syscall.h>
#include <drivers/i2c.h>

static bool i2c_parse(const char *s, unsigned long *out)
{
	if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
		return sscanf(s + 2, "%lx", out) == 1;

	return sscanf(s, "%lu", out) == 1;
}

static int i2c_usage(const char *name)
{
	printf("Usage: %s <command> [args]\n\n", name);
	printf("Commands:\n");
	printf("\tscan\n");
	printf("\trd <addr> <reg> [len]\n");
	printf("\trd16 <addr> <reg> [len]\n");
	printf("\twr <addr> <reg> <val>\n");
	printf("\twr16 <addr> <reg> <val>\n");
	printf("\t(addresses/registers/values accept decimal or 0x hex)\n");
	return 0;
}

static int i2c_req(int fd, int request, unsigned long addr, unsigned long reg,
		   uint8_t *buf, size_t len)
{
	struct i2c_req req;

	req.addr = (uint16_t)addr;
	req.reg = (uint16_t)reg;
	req.buf = buf;
	req.len = len;

	return ioctl(fd, request, &req);
}

static int cmd_i2c(int argc, char **argv)
{
	unsigned long addr, reg, len;
	int fd, rc = 0;

	fd = open("/dev/i2c0", O_RDWR);
	if (fd < 0) {
		fprintf(stderr, "%s: /dev/i2c0 is not mounted\n", argv[0]);
		return -1;
	}

	if (argc < 2 || strcmp(argv[1], "--help") == 0) {
		i2c_usage(argv[0]);
		goto out;
	}

	if (strcmp(argv[1], "scan") == 0 && argc == 2) {
		unsigned long a;
		int found = 0, buserr = 0;

		printf("scanning I2C0 (0x03..0x77)...\n");
		for (a = 0x03; a <= 0x77; a++) {
			rc = i2c_req(fd, I2C_CTRL_PROBE, a, 0, NULL, 0);
			if (rc > 0) {
				printf("  found 0x%02lx\n", a);
				found++;
			} else if (rc < 0) {
				if (buserr == 0)
					printf("  0x%02lx: bus error\n", a);
				buserr++;
			}
		}

		printf("%d device(s) found", found);
		if (found == 0 && buserr != 0)
			printf("  [bus error on %d address(es)]", buserr);
		printf("\n");
		rc = 0;
		goto out;
	}

	if (strcmp(argv[1], "rd") == 0 && (argc == 4 || argc == 5)) {
		uint8_t buf[32];
		unsigned long i;

		len = 1;
		if (!i2c_parse(argv[2], &addr) || !i2c_parse(argv[3], &reg) ||
		    (argc == 5 && !i2c_parse(argv[4], &len)) ||
		    len == 0 || len > sizeof(buf)) {
			fprintf(stderr, "%s: invalid arguments\n", argv[0]);
			rc = -1;
			goto out;
		}

		if (i2c_req(fd, I2C_CTRL_READ_REGS, addr, reg, buf, len) < 0) {
			fprintf(stderr, "%s: read failed\n", argv[0]);
			rc = -1;
			goto out;
		}

		printf("0x%02lx[0x%02lx] =", addr, reg);
		for (i = 0; i < len; i++)
			printf(" %02x", buf[i]);
		printf("\n");
		goto out;
	}

	if (strcmp(argv[1], "rd16") == 0 && (argc == 4 || argc == 5)) {
		uint8_t buf[32];
		unsigned long i;

		len = 1;
		if (!i2c_parse(argv[2], &addr) || !i2c_parse(argv[3], &reg) ||
		    (argc == 5 && !i2c_parse(argv[4], &len)) ||
		    len == 0 || len > sizeof(buf)) {
			fprintf(stderr, "%s: invalid arguments\n", argv[0]);
			rc = -1;
			goto out;
		}

		if (i2c_req(fd, I2C_CTRL_READ_REGS16, addr, reg, buf, len) < 0) {
			fprintf(stderr, "%s: read failed\n", argv[0]);
			rc = -1;
			goto out;
		}

		printf("0x%02lx[0x%04lx] =", addr, reg);
		for (i = 0; i < len; i++)
			printf(" %02x", buf[i]);
		printf("\n");
		goto out;
	}

	if (strcmp(argv[1], "wr") == 0 && argc == 5) {
		unsigned long val;
		uint8_t v;

		if (!i2c_parse(argv[2], &addr) || !i2c_parse(argv[3], &reg) ||
		    !i2c_parse(argv[4], &val)) {
			fprintf(stderr, "%s: invalid arguments\n", argv[0]);
			rc = -1;
			goto out;
		}

		v = (uint8_t)val;
		if (i2c_req(fd, I2C_CTRL_WRITE_REG8, addr, reg, &v, 1) < 0) {
			fprintf(stderr, "%s: write failed\n", argv[0]);
			rc = -1;
			goto out;
		}

		printf("0x%02lx[0x%02lx] <- 0x%02lx\n", addr, reg, val);
		goto out;
	}

	if (strcmp(argv[1], "wr16") == 0 && argc == 5) {
		unsigned long val;
		uint8_t v;

		if (!i2c_parse(argv[2], &addr) || !i2c_parse(argv[3], &reg) ||
		    !i2c_parse(argv[4], &val)) {
			fprintf(stderr, "%s: invalid arguments\n", argv[0]);
			rc = -1;
			goto out;
		}

		v = (uint8_t)val;
		if (i2c_req(fd, I2C_CTRL_WRITE_REG16, addr, reg, &v, 1) < 0) {
			fprintf(stderr, "%s: write failed\n", argv[0]);
			rc = -1;
			goto out;
		}

		printf("0x%02lx[0x%04lx] <- 0x%02lx\n", addr, reg, val);
		goto out;
	}

	i2c_usage(argv[0]);
	rc = -1;

out:
	close(fd);
	return rc;
}
REGISTER_CMD(i2c, cmd_i2c,
	     "i2c scan|rd|rd16|wr|wr16 <addr> <reg> [len|val]");
