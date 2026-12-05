#ifndef __DRIVERS_FLASH_H__
#define __DRIVERS_FLASH_H__

#include <types.h>

/*
 * ESP32-P4 SPI NOR flash, through the mask-ROM routines.
 *
 * Offsets are PHYSICAL (0-based, the same numbers esptool uses).  The XIP
 * view of a byte is 0x40000000 + offset.
 *
 * Erase granularity is 4 KB (sector) or 64 KB (block).  Writes are
 * 4-byte aligned internally; callers may pass any offset/length.
 */
#define FLASH_BASE_XIP      0x40000000UL
#define FLASH_SIZE          0x01000000UL    /* 16 MB */
#define FLASH_SECTOR_SIZE   0x00001000UL    /* 4 KB  */
#define FLASH_BLOCK_SIZE    0x00010000UL    /* 64 KB */

/* One-time unlock (clears the block-protect bits).  Safe to call twice. */
int flashInit(void);

/* Erase [offset, offset+len).  Both must be 4 KB aligned. */
int flashErase(uint32_t offset, uint32_t len);

/* Write len bytes from buf to flash.  The range must already be erased. */
int flashWrite(uint32_t offset, const void *buf, uint32_t len);

/* Read len bytes from flash into buf. */
int flashRead(uint32_t offset, void *buf, uint32_t len);

/* CRC32 (poly 0xEDB88320, same as zlib) of a flash range. */
uint32_t flashCrc32(uint32_t offset, uint32_t len);

/* Incremental CRC32: pass 0xFFFFFFFF to start, xor with 0xFFFFFFFF at the
 * end.  flashCrc32Buffer() is the one-shot form. */
uint32_t flashCrc32Update(uint32_t crc, const void *buf, uint32_t len);

/* CRC32 of a RAM buffer. */
uint32_t flashCrc32Buffer(const void *buf, uint32_t len);

/* Compare flash against a RAM buffer.  Returns 0 on match. */
int flashVerify(uint32_t offset, const void *buf, uint32_t len);

/*
 * Jump to an XIP image at a physical flash offset (default firmware is at
 * 0x00100000).  This disables interrupts, releases the second HP core and
 * never returns when the jump succeeds.
 */
int flash_jump(uint32_t offset);

/*
 * Legacy shell helper: addr may be physical (0x0000....) or XIP
 * (0x4000....).  If overwrite is true, the covering sectors are erased
 * first.  Returns the number of bytes written, or 0 on error.
 */
size_t flash_program(void * const addr, const void * const buf,
		size_t len, bool overwrite);

#endif /* __DRIVERS_FLASH_H__ */
