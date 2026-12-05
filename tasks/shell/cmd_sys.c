/*
 * System/memory/hardware commands for the YaOS shell.
 */

#include <foundation.h>
#include "shell.h"

#include <string.h>
#include <stdlib.h>
#include <kernel/page.h>
#include <kernel/systick.h>
#include <kernel/timer.h>
#include <kernel/power.h>
#include <kernel/task.h>
#include <kernel/syscall.h>
#include <drivers/fat.h>
#include <drivers/sdblock.h>

static int cmd_mem(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	printf("PSRAM heap: %u bytes free\n", (unsigned int)getfree());
	printf("L2MEM heap: %u bytes free\n", (unsigned int)getfree_l2());
	return 0;
}
REGISTER_CMD(mem, cmd_mem, "memory usage");

static int cmd_psram(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	printf("PSRAM heap: %u bytes free\n", (unsigned int)getfree());
	return 0;
}
REGISTER_CMD(psram, cmd_psram, "PSRAM usage");

static int cmd_uptime(int argc, char **argv)
{
	unsigned int secs = systick / (sysfreq ? sysfreq : 1);

	(void)argc;
	(void)argv;
	printf("up %u seconds (%u ticks, %u Hz)\n", secs, systick, sysfreq);
	return 0;
}
REGISTER_CMD(uptime, cmd_uptime, "show uptime");

static int cmd_date(int argc, char **argv)
{
	unsigned int secs = systick / (sysfreq ? sysfreq : 1);

	(void)argc;
	(void)argv;
	printf("uptime: %u s (no RTC)\n", secs);
	return 0;
}
REGISTER_CMD(date, cmd_date, "show time");

static int cmd_sleep(int argc, char **argv)
{
	int ms;

	if (argc != 2)
		return -1;

	ms = atoi(argv[1]);
	if (ms < 0)
		return -1;

	msleep(ms);
	return 0;
}
REGISTER_CMD(sleep, cmd_sleep, "sleep milliseconds");

static int cmd_kill(int argc, char **argv)
{
	if (argc != 2)
		return -1;
	printf("kill: task teardown is not implemented yet\n");
	return 0;
}
REGISTER_CMD(kill, cmd_kill, "kill task");

static int cmd_reset(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	puts("rebooting...\n");
	reboot();
	return 0;
}
REGISTER_CMD(reset, cmd_reset, "reboot the board");
REGISTER_CMD(reboot, cmd_reset, "reboot the board");

static int cmd_shutdown(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	shutdown(1);
	return 0;
}
REGISTER_CMD(shutdown, cmd_shutdown, "power off");

static int cmd_sd(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	printf("SD present=%d highcap=%d width=%d blocks=%u (%u MiB)\n",
	       sd_present ? 1 : 0, sd_hc ? 1 : 0, sd_width,
	       (unsigned int)sd_blocks,
	       (unsigned int)((sd_blocks / 2) / 1024));
	return 0;
}
REGISTER_CMD(sd, cmd_sd, "show SD card info");

static int cmd_format(int argc, char **argv)
{
	const char *label = argc > 1 ? argv[1] : FAT_DEFAULT_LABEL;

	printf("formatting /sd as FAT (%s)...\n", label);
	if (fatFormat(label)) {
		printf("format failed\n");
		return 0;
	}
	printf("format done\n");
	return 0;
}
REGISTER_CMD(format, cmd_format, "format [label]");
