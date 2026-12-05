#ifndef _SDBLK_H_
#define _SDBLK_H_

/*
 * sdblock.h - SD card device (SD0) for the ESP32-P4.
 *
 * A 512 byte block device on slot 0 of the SDMMC host controller, which is
 * the board's microSD socket.  Two layers make the stack:
 *
 *   - this layer owns the card: identification (CMD0 ... ACMD6), the CID/CSD
 *     and capacity decode, the sector cursor and the R1 error policy;
 *   - the host layer (see <drivers/sdmmc.h>) owns the hardware: pads, clock
 *     tree, command engine and IDMAC.  The card layer never touches a
 *     register, it only goes through the host's control ops.
 *
 * This header is what the FAT library and any raw block user consume.
 */

#include <stdbool.h>
#include <stdint.h>
#include <types.h>
#include <drivers/sdmmc.h>
#include "fat_types.h"

#define SD_MAX_BLOCKS   0x00FFFFFFUL

/* ------------------------------------------------------------------ */
/* Device interface                                                    */
/* ------------------------------------------------------------------ */

/** Information about the card, for SD_CTRL_INFO. */
struct sdinfo
{
    uint32_t blocks;        /* capacity in 512 byte blocks      */
    uint32_t card_clk_khz;  /* bus clock in kHz while working   */
    uint16_t rca;           /* relative card address            */
    uint8_t  present;       /* 1 once a card answered           */
    uint8_t  highcap;       /* 1 for SDHC/SDXC (block addressed)*/
    uint8_t  bus_width;     /* 1 or 4 data lines                */
    uint8_t  reserved;
};

/* sdblkControl() functions. */
#define SD_CTRL_PRESENT   0x30	/* 1 when a card is usable            */
#define SD_CTRL_SEEK      0x31	/* arg1 = LBA for the next read       */
#define SD_CTRL_BLOCKS    0x32	/* capacity in 512 byte blocks        */
#define SD_CTRL_HIGHCAP   0x33	/* 1 for block addressed cards        */
#define SD_CTRL_INFO      0x34	/* arg1 = struct sdinfo *             */
#define SD_CTRL_RESET     0x35	/* drop the card and identify it again*/
#define SD_CTRL_OCR       0x36	/* operating conditions register (R7) */
#define SD_CTRL_CID       0x37	/* arg1 = uint32_t[4], CID, MSB first */
#define SD_CTRL_CSD       0x38	/* arg1 = uint32_t[4], CSD, MSB first */

/* Card state, for diagnostics and for code that reports on the volume. */
extern bool sd_present;
extern bool sd_hc;                  /* SDHC/SDXC (block addressed)     */
extern uint32_t sd_rca;
extern uint32_t sd_blocks;
extern uint8_t sd_width;
extern uint32_t sd_ocr;
extern uint32_t sd_cid[4];          /* most significant word first     */
extern uint32_t sd_csd[4];

/* Convenience accessors, usable without going through any device table. */
uint32_t sd_capacity_blocks(void);
int sd_is_up(void);

/* ------------------------------------------------------------------ */
/* Card layer: identification, init, block ops                       */
/* ------------------------------------------------------------------ */

int sdblkInit(void);
int sdblkOpen(void);
int sdblkClose(void);
int sdblkRead(void *buf, size_t len);
int sdblkWrite(const void *buf, size_t len);
int sdblkSeek(long offset);
int sdblkControl(int func, long arg1, long arg2);

/* ------------------------------------------------------------------ */
/* FAT library disk hooks                                              */
/* ------------------------------------------------------------------ */
/* These are the hooks the FAT library (see <drivers/fatfs>) attaches to the
 * card: \p sector_count sectors at \p sector, in either direction.  A run of
 * N sectors is one card lock + a single SEEK. */

int sd_init(void);
int sd_readsector(uint32 sector, uint8 *buffer, uint32 sector_count);
int sd_writesector(uint32 sector, uint8 *buffer, uint32 sector_count);

#endif				/* _SDBLK_H_ */
