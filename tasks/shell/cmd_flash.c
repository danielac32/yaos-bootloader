/*
 * flash - inspect and program the SPI NOR through the mask ROM.
 *
 *   flash info
 *   flash test  [offset [len]]     erase + write + read + crc
 *   flash erase <offset> <len>     4 KB aligned
 *   flash read  <offset> <len>     hex dump
 *   flash write <offset> <len>     pattern write (region must be erased)
 *   flash file  <offset> <path>    SD file -> flash, then crc
 *   flash crc   <offset> <len>
 *   flash <dst> <src> <len>        legacy RAM -> flash (no erase)
 *
 * Offsets are physical (the numbers esptool uses).
 */

#include "shell.h"
#include <foundation.h>
#include <string.h>
#include <stdlib.h>
#include <drivers/flash.h>
#include <kernel/mm.h>
#include "fsutil.h"
#include "fat_filelib.h"

#define FLASH_IO_CHUNK	4096

static bool flash_ready;

static bool flash_parse_u32(const char *s, uint32_t *out)
{
	char *end;
	long v;

	if (s == NULL || *s == '\0')
		return FALSE;

	v = strtol(s, &end, 0);
	if (end == s || *end != '\0' || v < 0)
		return FALSE;

	*out = (uint32_t)v;
	return TRUE;
}

static bool flash_range_ok(uint32_t offset, uint32_t len, uint32_t align)
{
	if (len == 0 || (offset & (align - 1)) || (len & (align - 1)))
		return FALSE;
	if (offset > FLASH_SIZE || len > FLASH_SIZE - offset)
		return FALSE;
	return TRUE;
}

static void flash_usage(void)
{
	printf("Usage: flash <command> ...\n\n");
	printf("  flash info\n");
	printf("  flash test  [offset [len]]   erase+write+read+crc (0xF00000, 4K)\n");
	printf("  flash erase <offset> <len>   4K-aligned erase\n");
	printf("  flash read  <offset> <len>   hex dump\n");
	printf("  flash write <offset> <len>   pattern write (must be erased)\n");
	printf("  flash file  <offset> <path>  SD file -> flash, then crc\n");
	printf("  flash crc   <offset> <len>\n");
	printf("  flash boot  [offset]         jump to XIP+offset (default 0x100000)\n");
	printf("  flash <dst> <src> <len>      legacy RAM -> flash\n");
}

static int flash_cmd_info(void)
{
	printf("SPI NOR : %u MB, XIP at 0x%08x\n",
	       (unsigned)(FLASH_SIZE >> 20), (unsigned)FLASH_BASE_XIP);
	printf("Sector  : %u bytes\n", (unsigned)FLASH_SECTOR_SIZE);
	printf("Block   : %u bytes\n", (unsigned)FLASH_BLOCK_SIZE);
	printf("Layout  : (physical offsets, planned)\n");
	printf("  SBL    0x00002000\n");
	printf("  YaOS   0x00005000 .. 0x00100000   (1 MB)\n");
	printf("  Xinu   0x00100000 .. 0x00800000   (7 MB)\n");
	printf("  ULP    0x00800000 .. 0x00810000   (64 KB)\n");
	printf("  data   0x00810000 .. 0x01000000\n");
	printf("  test   0x00F00000 (scratch, test only)\n");
	return OK;
}

static int flash_cmd_test(int argc, char **argv)
{
	uint32_t offset = 0x00F00000u;
	uint32_t len = FLASH_SECTOR_SIZE;
	uint8_t *wbuf, *rbuf;
	uint32_t crc_w, crc_r;
	uint32_t i;
	int rc = SYSERR;

	if (argc > 3)
		return flash_usage(), SYSERR;
	if (argc >= 2 && !flash_parse_u32(argv[1], &offset))
		return flash_usage(), SYSERR;
	if (argc >= 3 && !flash_parse_u32(argv[2], &len))
		return flash_usage(), SYSERR;

	if (!flash_range_ok(offset, len, FLASH_SECTOR_SIZE)) {
		fprintf(stderr, "flash test: range must be 4 KB aligned and inside flash\n");
		return SYSERR;
	}

	wbuf = kmalloc(len);
	rbuf = kmalloc(len);
	if (wbuf == NULL || rbuf == NULL) {
		fprintf(stderr, "flash test: out of memory (%u bytes x2)\n",
			(unsigned)len);
		kfree(wbuf);
		kfree(rbuf);
		return SYSERR;
	}

	for (i = 0; i < len; i++)
		wbuf[i] = (uint8_t)(i * 37u + 11u);

	printf("flash test: 0x%08x..0x%08x (%u bytes)\n",
	       (unsigned)offset, (unsigned)(offset + len), (unsigned)len);

	printf("  erase   ... ");
	if (flashErase(offset, len)) {
		printf("FAIL\n");
		goto out;
	}
	printf("ok\n");

	printf("  write   ... ");
	if (flashWrite(offset, wbuf, len)) {
		printf("FAIL\n");
		goto out;
	}
	printf("ok\n");

	printf("  read    ... ");
	if (flashRead(offset, rbuf, len)) {
		printf("FAIL\n");
		goto out;
	}
	printf("ok\n");

	printf("  compare ... ");
	for (i = 0; i < len; i++) {
		if (wbuf[i] != rbuf[i]) {
			printf("FAIL at 0x%08x: wrote %02x read %02x\n",
			       (unsigned)(offset + i), wbuf[i], rbuf[i]);
			goto out;
		}
	}
	printf("ok\n");

	crc_w = flashCrc32Buffer(wbuf, len);
	crc_r = flashCrc32(offset, len);
	printf("  crc     ... ram %08x flash %08x %s\n",
	       (unsigned)crc_w, (unsigned)crc_r,
	       crc_w == crc_r ? "OK" : "MISMATCH");

	rc = (crc_w == crc_r) ? OK : SYSERR;
out:
	kfree(wbuf);
	kfree(rbuf);
	return rc;
}

static int flash_cmd_erase(int argc, char **argv)
{
	uint32_t offset, len;

	if (argc != 3)
		return flash_usage(), SYSERR;
	if (!flash_parse_u32(argv[1], &offset) ||
	    !flash_parse_u32(argv[2], &len)) {
		fprintf(stderr, "flash erase: bad number\n");
		return SYSERR;
	}
	if (!flash_range_ok(offset, len, FLASH_SECTOR_SIZE)) {
		fprintf(stderr, "flash erase: range must be 4 KB aligned and inside flash\n");
		return SYSERR;
	}

	if (flashErase(offset, len)) {
		fprintf(stderr, "flash erase: failed\n");
		return SYSERR;
	}

	printf("erased 0x%08x..0x%08x (%u bytes)\n",
	       (unsigned)offset, (unsigned)(offset + len), (unsigned)len);
	return OK;
}

static int flash_cmd_read(int argc, char **argv)
{
	uint32_t offset, len;
	uint8_t buf[16];
	uint32_t i, j;

	if (argc != 3)
		return flash_usage(), SYSERR;
	if (!flash_parse_u32(argv[1], &offset) ||
	    !flash_parse_u32(argv[2], &len)) {
		fprintf(stderr, "flash read: bad number\n");
		return SYSERR;
	}
	if ((offset & 3u) || offset > FLASH_SIZE ||
	    len > FLASH_SIZE - offset) {
		fprintf(stderr, "flash read: bad range\n");
		return SYSERR;
	}

	for (i = 0; i < len; i += 16) {
		uint32_t n = (len - i > 16) ? 16 : (len - i);

		if (flashRead(offset + i, buf, n)) {
			fprintf(stderr, "flash read: failed at 0x%08x\n",
				(unsigned)(offset + i));
			return SYSERR;
		}

		printf("%08x  ", (unsigned)(offset + i));
		for (j = 0; j < 16; j++) {
			if (j < n)
				printf("%02x ", buf[j]);
			else
				printf("   ");
		}
		printf(" |");
		for (j = 0; j < n; j++) {
			uint8_t c = buf[j];

			putchar((c >= 32 && c < 127) ? c : '.');
		}
		printf("|\n");
	}

	return OK;
}

static int flash_cmd_write(int argc, char **argv)
{
	uint32_t offset, len;
	uint8_t *buf;
	uint32_t i;
	int rc = SYSERR;

	if (argc != 3)
		return flash_usage(), SYSERR;
	if (!flash_parse_u32(argv[1], &offset) ||
	    !flash_parse_u32(argv[2], &len)) {
		fprintf(stderr, "flash write: bad number\n");
		return SYSERR;
	}
	if (!flash_range_ok(offset, len, 4u)) {
		fprintf(stderr, "flash write: bad range\n");
		return SYSERR;
	}

	buf = kmalloc(len);
	if (buf == NULL) {
		fprintf(stderr, "flash write: out of memory (%u bytes)\n",
			(unsigned)len);
		return SYSERR;
	}

	for (i = 0; i < len; i++)
		buf[i] = (uint8_t)(i * 37u + 11u);

	printf("write   ... ");
	if (flashWrite(offset, buf, len)) {
		printf("FAIL\n");
		goto out;
	}
	printf("ok\n");

	printf("verify  ... ");
	if (flashVerify(offset, buf, len)) {
		printf("FAIL\n");
		goto out;
	}
	printf("ok\n");
	rc = OK;
out:
	kfree(buf);
	return rc;
}

static int flash_cmd_file(int argc, char **argv)
{
	uint32_t offset;
	char path[FS_PATH_MAX];
	void *f;
	uint8_t *buf;
	long size, done;
	uint32_t crc, crc_flash;
	int rc = SYSERR;

	if (argc != 3)
		return flash_usage(), SYSERR;
	if (!flash_parse_u32(argv[1], &offset)) {
		fprintf(stderr, "flash file: bad offset\n");
		return SYSERR;
	}
	if (offset & (FLASH_SECTOR_SIZE - 1)) {
		fprintf(stderr, "flash file: offset must be 4 KB aligned\n");
		return SYSERR;
	}
	if (offset >= FLASH_SIZE) {
		fprintf(stderr, "flash file: offset outside flash\n");
		return SYSERR;
	}
	if (!fs_mounted()) {
		fprintf(stderr, "flash file: no FAT volume mounted\n");
		return SYSERR;
	}
	if (!fs_resolve(argv[2], path, sizeof(path))) {
		fprintf(stderr, "flash file: path too long\n");
		return SYSERR;
	}

	f = fl_fopen(path, "r");
	if (f == NULL) {
		fprintf(stderr, "flash file: %s: cannot open\n", path);
		return SYSERR;
	}

	fl_fseek(f, 0, SEEK_END);
	size = fl_ftell(f);
	fl_fseek(f, 0, SEEK_SET);

	if (size <= 0) {
		fprintf(stderr, "flash file: %s: empty or unreadable\n", path);
		fl_fclose(f);
		return SYSERR;
	}
	if ((uint32_t)size > FLASH_SIZE - offset) {
		fprintf(stderr, "flash file: %s: %ld bytes do not fit at 0x%08x\n",
			path, size, (unsigned)offset);
		fl_fclose(f);
		return SYSERR;
	}

	buf = kmalloc(FLASH_IO_CHUNK);
	if (buf == NULL) {
		fprintf(stderr, "flash file: out of memory\n");
		fl_fclose(f);
		return SYSERR;
	}

	printf("flash file: %s -> 0x%08x (%ld bytes)\n",
	       path, (unsigned)offset, size);

	printf("  erase   ... ");
	if (flashErase(offset, ((uint32_t)size + FLASH_SECTOR_SIZE - 1) &
		       ~(FLASH_SECTOR_SIZE - 1))) {
		printf("FAIL\n");
		goto out;
	}
	printf("ok\n");

	crc = 0xFFFFFFFFu;
	done = 0;
	while (done < size) {
		long n = size - done;
		int got;

		if (n > FLASH_IO_CHUNK)
			n = FLASH_IO_CHUNK;

		got = fl_fread(buf, 1, (int)n, f);
		if (got != n) {
			fprintf(stderr, "  read error at %ld\n", done);
			goto out;
		}

		crc = flashCrc32Update(crc, buf, (uint32_t)n);

		if (flashWrite(offset + (uint32_t)done, buf, (uint32_t)n)) {
			fprintf(stderr, "  write error at 0x%08x\n",
				(unsigned)(offset + (uint32_t)done));
			goto out;
		}

		done += n;
		printf("\r  write   ... %ld/%ld", done, size);
	}
	printf("\r  write   ... %ld/%ld ok\n", size, size);

	crc ^= 0xFFFFFFFFu;
	printf("  verify  ... ");
	crc_flash = flashCrc32(offset, (uint32_t)size);
	printf("file %08x flash %08x %s\n",
	       (unsigned)crc, (unsigned)crc_flash,
	       crc == crc_flash ? "OK" : "MISMATCH");

	rc = (crc == crc_flash) ? OK : SYSERR;
out:
	fl_fclose(f);
	kfree(buf);
	return rc;
}

static int flash_cmd_crc(int argc, char **argv)
{
	uint32_t offset, len;

	if (argc != 3)
		return flash_usage(), SYSERR;
	if (!flash_parse_u32(argv[1], &offset) ||
	    !flash_parse_u32(argv[2], &len)) {
		fprintf(stderr, "flash crc: bad number\n");
		return SYSERR;
	}
	if ((offset & 3u) || offset > FLASH_SIZE ||
	    len > FLASH_SIZE - offset) {
		fprintf(stderr, "flash crc: bad range\n");
		return SYSERR;
	}

	printf("%08x\n", (unsigned)flashCrc32(offset, len));
	return OK;
}

int flash_jump(uint32_t offset)
{
	uint32_t entry;

	entry = FLASH_BASE_XIP + offset;
	printf("jumping to 0x%08x (flash 0x%08x)\n",
	       (unsigned)entry, (unsigned)offset);
	printf("warning: this is a one-way jump (no return)\n");

	/* let UART flush */
	for (volatile uint32_t i = 0; i < 2000000u; i++)
		__asm__ __volatile__("nop");

	__asm__ __volatile__("csrci mstatus, 8" ::: "memory"); /* disable global IRQs */
	__asm__ __volatile__("csrw mie, zero" ::: "memory");     /* disable local IRQ sources */
	__asm__ __volatile__("fence" ::: "memory");

	/* Release core1 from reset to Xinu entry (SBL-style), then core0 jumps. */
	{
		volatile uint32_t *boot_addr = (volatile uint32_t *)0x50110164u; /* BOOT_ADDR_HP_CORE1 */
		volatile uint32_t *clk0      = (volatile uint32_t *)0x500E6014u; /* SOC_CLK_CTRL0 */
		volatile uint32_t *rst0      = (volatile uint32_t *)0x500E60C0u; /* HP_RST_EN0 */
		uint32_t v;

		v = *rst0; v |= (1u << 8); *rst0 = v;   /* hold core1 in reset */
		*boot_addr = entry;
		v = *clk0; v |= (1u << 4); *clk0 = v;    /* enable core1 clock */
		__asm__ __volatile__("fence" ::: "memory");
		v = *rst0; v &= ~(1u << 8); *rst0 = v;  /* release core1 */
		__asm__ __volatile__("fence" ::: "memory");
	}

	__asm__ __volatile__("fence.i" ::: "memory");
	((void (*)(void))(uintptr_t)entry)();
	for (;;)
		__asm__ __volatile__("wfi");
	return OK;
}

static int flash_cmd_boot(int argc, char **argv)
{
	uint32_t offset = 0x00100000u;

	if (argc > 2)
		return flash_usage(), SYSERR;
	if (argc == 2 && !flash_parse_u32(argv[1], &offset)) {
		fprintf(stderr, "flash boot: bad offset\n");
		return SYSERR;
	}

	return flash_jump(offset);
}

static int flash_cmd_legacy(int argc, char **argv)
{
	uint32_t dst, src, len;
	int written;

	if (argc != 4)
		return -EINVAL;
	if (!flash_parse_u32(argv[1], &dst) ||
	    !flash_parse_u32(argv[2], &src) ||
	    !flash_parse_u32(argv[3], &len)) {
		fprintf(stderr, "flash: bad number\n");
		return SYSERR;
	}

	printf("flash %u bytes from 0x%08x to 0x%08x\n",
	       (unsigned)len, (unsigned)src, (unsigned)dst);

	written = (int)flash_program((void *)(uintptr_t)dst,
			(const void *)(uintptr_t)src, len, FALSE);
	printf("%d bytes written\n", written);

	return written ? OK : SYSERR;
}

static int cmd_flash(int argc, char **argv)
{
	if (!flash_ready) {
		if (flashInit() != 0) {
			fprintf(stderr, "flash: unlock failed\n");
			return SYSERR;
		}
		flash_ready = TRUE;
	}

	if (argc < 2)
		return flash_usage(), SYSERR;

	if (strcmp(argv[1], "info") == 0 && argc == 2)
		return flash_cmd_info();
	if (strcmp(argv[1], "test") == 0)
		return flash_cmd_test(argc - 1, argv + 1);
	if (strcmp(argv[1], "erase") == 0)
		return flash_cmd_erase(argc - 1, argv + 1);
	if (strcmp(argv[1], "read") == 0)
		return flash_cmd_read(argc - 1, argv + 1);
	if (strcmp(argv[1], "write") == 0)
		return flash_cmd_write(argc - 1, argv + 1);
	if (strcmp(argv[1], "file") == 0)
		return flash_cmd_file(argc - 1, argv + 1);
	if (strcmp(argv[1], "crc") == 0)
		return flash_cmd_crc(argc - 1, argv + 1);
	if (strcmp(argv[1], "boot") == 0)
		return flash_cmd_boot(argc - 1, argv + 1);

	if (argc == 4)
		return flash_cmd_legacy(argc, argv);

	return flash_usage(), SYSERR;
}
REGISTER_CMD(flash, cmd_flash, "flash info|test|erase|read|write|file|crc|boot");
