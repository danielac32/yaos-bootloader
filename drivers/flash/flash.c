/*
 * ESP32-P4 SPI NOR flash driver over the mask ROM.
 *
 * The ROM spiflash routines take over the SPI1 controller.  While they run,
 * the external-memory (L2) cache must be parked, so:
 *
 *   - the low-level erase/write/read helpers live in .l2text (L2MEM);
 *   - the bounce buffer lives in .bss (L2MEM);
 *   - task stacks are L2MEM (kmalloc() now uses the L2MEM heap);
 *   - interrupts are disabled for one sector/block/chunk at a time.
 *
 * Offsets are PHYSICAL (0-based, the same numbers esptool uses).  The XIP
 * view of a byte is 0x40000000 + offset.
 */

#include <kernel/interrupt.h>
#include <drivers/flash.h>

/* Mask-ROM entry points (declared as linker symbols in esp32p4.ld). */
extern int esp_rom_spiflash_unlock(void);
extern int esp_rom_spiflash_erase_sector(uint32_t sector_num);
extern int esp_rom_spiflash_erase_block(uint32_t block_num);
extern int esp_rom_spiflash_write(uint32_t dest_addr, const uint32_t *src,
		int32_t len);
extern int esp_rom_spiflash_read(uint32_t src_addr, uint32_t *dest,
		int32_t len);
extern int esp_rom_spiflash_config_param(uint32_t deviceId, uint32_t chip_size,
		uint32_t block_size, uint32_t sector_size, uint32_t page_size,
		uint32_t status_mask);

extern int Cache_WriteBack_All(uint32_t map);
extern int Cache_Invalidate_Addr(uint32_t map, uint32_t addr, uint32_t size);
extern uint32_t Cache_Suspend_L2_Cache(void);
extern void Cache_Resume_L2_Cache(uint32_t autoload);

/* Same values as soc/esp32p4 rom/cache.h. */
#define CACHE_MAP_L1_ICACHE_0	(1u << 0)
#define CACHE_MAP_L1_ICACHE_1	(1u << 1)
#define CACHE_MAP_L1_ICACHE_MASK	(CACHE_MAP_L1_ICACHE_0 | CACHE_MAP_L1_ICACHE_1)
#define CACHE_MAP_L1_DCACHE	(1u << 4)
#define CACHE_MAP_L2_CACHE	(1u << 5)
#define CACHE_MAP_INVALIDATE	(CACHE_MAP_L1_DCACHE | CACHE_MAP_L2_CACHE)

extern char _l2text[];
extern char _el2text[];

/* One sector: big enough to make block erases rare, small enough to keep
 * the L2MEM cost low.  Must be 4-byte aligned and a multiple of 4. */
#define FLASH_BOUNCE_SIZE	4096u

static uint8_t flash_bounce[FLASH_BOUNCE_SIZE] __attribute__((aligned(4)));

static uint32_t flash_crc32_update(uint32_t crc, const uint8_t *p, uint32_t n)
{
	while (n--) {
		int i;

		crc ^= *p++;
		for (i = 0; i < 8; i++)
			crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
	}
	return crc;
}

/* ------------------------------------------------------------------ *
 * Code that runs with the external-memory cache parked.
 *
 * These functions must not touch flash or PSRAM: only L2MEM (code, stack,
 * bounce buffer) and the mask ROM.  Marked .l2text so the linker copies
 * them into L2MEM at boot (startup.S).
 * ------------------------------------------------------------------ */

static int __attribute__((section(".l2text"), noinline))
flash_erase_raw(uint32_t offset, uint32_t len)
{
	unsigned int flags;
	int rc;

	irq_save(flags);
	if (len >= FLASH_BLOCK_SIZE)
		rc = esp_rom_spiflash_erase_block(offset / FLASH_BLOCK_SIZE);
	else
		rc = esp_rom_spiflash_erase_sector(offset / FLASH_SECTOR_SIZE);
	irq_restore(flags);
	return rc;
}

static int __attribute__((section(".l2text"), noinline))
flash_write_raw(uint32_t offset, const uint32_t *src, uint32_t len)
{
	unsigned int flags;
	int rc;

	irq_save(flags);
	rc = esp_rom_spiflash_write(offset, src, (int32_t)len);
	irq_restore(flags);
	return rc;
}

static int __attribute__((section(".l2text"), noinline))
flash_read_raw(uint32_t offset, uint32_t *dst, uint32_t len)
{
	unsigned int flags;
	int rc;

	irq_save(flags);
	rc = esp_rom_spiflash_read(offset, dst, (int32_t)len);
	irq_restore(flags);
	return rc;
}

/* ------------------------------------------------------------------ *
 * Public API
 * ------------------------------------------------------------------ */

int flashInit(void)
{
	/* Set chip size to 16MB so ROM allows ops above the default 2MB limit.
	 * Must run from normal context (not during cache-suspended flash op). */
	esp_rom_spiflash_config_param(0, 16u * 1024u * 1024u, 64u * 1024u,
			4096u, 256u, 0xffffu);
	return 0;
}

int flashErase(uint32_t offset, uint32_t len){
	if (!len || (offset & (FLASH_SECTOR_SIZE - 1)) ||
			(len & (FLASH_SECTOR_SIZE - 1)))
		return -1;
	if (offset > FLASH_SIZE || len > FLASH_SIZE - offset)
		return -1;

	while (len) {
		uint32_t chunk;

		if ((offset & (FLASH_BLOCK_SIZE - 1)) == 0 &&
				len >= FLASH_BLOCK_SIZE)
			chunk = FLASH_BLOCK_SIZE;
		else
			chunk = FLASH_SECTOR_SIZE;

		if (flash_erase_raw(offset, chunk))
			return -1;

		offset += chunk;
		len -= chunk;
	}

	return 0;
}

int flashWrite(uint32_t offset, const void *buf, uint32_t len)
{
	const uint8_t *src = buf;
	uint32_t done = 0;

	if (!buf || !len || (offset & 3u))
		return -1;
	if (offset > FLASH_SIZE || len > FLASH_SIZE - offset)
		return -1;

	while (done < len) {
		uint32_t chunk = len - done;
		uint32_t padded;
		uint32_t i;

		if (chunk > FLASH_BOUNCE_SIZE)
			chunk = FLASH_BOUNCE_SIZE;

		/* Copy while the cache is still on: src may be PSRAM. */
		for (i = 0; i < chunk; i++)
			flash_bounce[i] = src[done + i];

		padded = (chunk + 3u) & ~3u;
		for (i = chunk; i < padded; i++)
			flash_bounce[i] = 0xFF;

		if (flash_write_raw(offset + done,
				(const uint32_t *)flash_bounce, padded))
			return -1;

		done += chunk;
	}

	return 0;
}

int flashRead(uint32_t offset, void *buf, uint32_t len)
{
	uint8_t *dst = buf;
	uint32_t done = 0;

	if (!buf || !len || (offset & 3u))
		return -1;
	if (offset > FLASH_SIZE || len > FLASH_SIZE - offset)
		return -1;

	while (done < len) {
		uint32_t chunk = len - done;
		uint32_t padded;
		uint32_t i;

		if (chunk > FLASH_BOUNCE_SIZE)
			chunk = FLASH_BOUNCE_SIZE;

		padded = (chunk + 3u) & ~3u;
		if (flash_read_raw(offset + done, (uint32_t *)flash_bounce,
				padded))
			return -1;

		for (i = 0; i < chunk; i++)
			dst[done + i] = flash_bounce[i];

		done += chunk;
	}

	return 0;
}

int flashVerify(uint32_t offset, const void *buf, uint32_t len)
{
	const uint8_t *src = buf;
	uint32_t done = 0;

	if (!buf || !len || (offset & 3u))
		return -1;
	if (offset > FLASH_SIZE || len > FLASH_SIZE - offset)
		return -1;

	while (done < len) {
		uint32_t chunk = len - done;
		uint32_t padded;
		uint32_t i;

		if (chunk > FLASH_BOUNCE_SIZE)
			chunk = FLASH_BOUNCE_SIZE;

		padded = (chunk + 3u) & ~3u;
		if (flash_read_raw(offset + done, (uint32_t *)flash_bounce,
				padded))
			return -1;

		for (i = 0; i < chunk; i++) {
			if (src[done + i] != flash_bounce[i])
				return -1;
		}

		done += chunk;
	}

	return 0;
}

uint32_t flashCrc32(uint32_t offset, uint32_t len)
{
	uint32_t crc = 0xFFFFFFFFu;
	uint32_t done = 0;

	while (done < len) {
		uint32_t chunk = len - done;
		uint32_t padded;

		if (chunk > FLASH_BOUNCE_SIZE)
			chunk = FLASH_BOUNCE_SIZE;

		padded = (chunk + 3u) & ~3u;
		if (flash_read_raw(offset + done, (uint32_t *)flash_bounce,
				padded))
			return 0;

		crc = flash_crc32_update(crc, flash_bounce, chunk);
		done += chunk;
	}

	return crc ^ 0xFFFFFFFFu;
}

uint32_t flashCrc32Update(uint32_t crc, const void *buf, uint32_t len)
{
	return flash_crc32_update(crc, buf, len);
}

uint32_t flashCrc32Buffer(const void *buf, uint32_t len)
{
	return flash_crc32_update(0xFFFFFFFFu, buf, len) ^ 0xFFFFFFFFu;
}

size_t flash_program(void * const addr, const void * const buf,
		size_t len, bool overwrite)
{
	uint32_t offset = (uint32_t)(uintptr_t)addr;

	if (offset >= FLASH_BASE_XIP)
		offset -= FLASH_BASE_XIP;

	if (overwrite) {
		uint32_t start = offset & ~(FLASH_SECTOR_SIZE - 1);
		uint32_t end = (offset + (uint32_t)len +
				FLASH_SECTOR_SIZE - 1) &
				~(FLASH_SECTOR_SIZE - 1);

		if (flashErase(start, end - start))
			return 0;
	}

	if (flashWrite(offset, buf, (uint32_t)len))
		return 0;

	return len;
}
