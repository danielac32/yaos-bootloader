#ifndef _SDMMC_H_
#define _SDMMC_H_

#include <stdbool.h>
#include <stdint.h>

/* ------------------------------------------------------------------ */
/* Host device (SDMMC0)                                                */
/* ------------------------------------------------------------------ */
/* The SDHOST block is itself a device: the mechanical layer that owns the
 * pads, the clock tree, the command engine and the IDMAC.  The card layer
 * (device SD0, <sdblock.h>) drives it only through this interface, so the
 * card code never touches a register.
 *
 * The host keeps a cursor of its own: read() and write() move blocks at
 * that LBA and advance it.  The card keeps its own cursor on top and pushes
 * it down (SDMMC_CTRL_SEEK) before every transfer.
 */

/* One sector: the block a command moves, in either direction. */
#define SD_BLOCK_SIZE   512

struct sdcmd
{
    uint32_t arg;                   /* command argument                   */
    uint32_t r0;                    /* the short response, filled in      */
    uint8_t  idx;                   /* command index, 0..63               */
    uint8_t  resp;                  /* 0 none, 1 short (48 bit), 2 long   */
    uint8_t  crc;                   /* ask for response CRC checking      */
    uint8_t  pad;
};

/** What the host is doing, for SDMMC_CTRL_INFO and diagnostics. */
struct sdmmcinfo
{
    uint32_t host_khz;              /* block clock fed to both slots      */
    uint32_t card_khz;              /* this slot's card clock             */
    uint8_t  width;                 /* data lines the host drives (1 or 4)*/
    uint8_t  ready;                 /* 1 once the controller came up      */
    uint8_t  reserved[2];
};

/* sdmmcControl() functions. */
#define SDMMC_CTRL_SEEK     0x60    /* arg1 = LBA of the next transfer    */
#define SDMMC_CTRL_RATE     0x61    /* arg1 = SDMMC_RATE_*                */
#define SDMMC_CTRL_WIDTH    0x62    /* arg1 = 1 or 4 data lines           */
#define SDMMC_CTRL_CMD      0x63    /* arg1 = struct sdcmd *              */
#define SDMMC_CTRL_RESP     0x64    /* arg1 = uint32_t[4], last long resp */
#define SDMMC_CTRL_ADDRESSING 0x65 /* arg1: 0 byte addressed, 1 blocks   */
#define SDMMC_CTRL_INFO     0x66   /* arg1 = struct sdmmcinfo *          */

/* Symbolic clock rates, so the card layer does not carry divider numbers. */
#define SDMMC_RATE_PROBE    0       /* 400 kHz, identification            */
#define SDMMC_RATE_WORK     1       /* 20 MHz, transfer state             */

/* Commands. */
#define SD_CMD0_GO_IDLE            0
#define SD_CMD2_ALL_SEND_CID       2
#define SD_CMD3_SEND_RCA           3
#define SD_CMD7_SELECT             7
#define SD_CMD8_SEND_IF_COND       8
#define SD_CMD9_SEND_CSD           9
#define SD_CMD13_SEND_STATUS       13
#define SD_CMD16_SET_BLOCKLEN      16
#define SD_CMD17_READ_SINGLE       17
#define SD_CMD24_WRITE_SINGLE      24
#define SD_CMD55_APP_CMD           55
#define SD_ACMD6_SET_BUS_WIDTH     6
#define SD_ACMD41_SEND_OP_COND     41

/* R1 response bits. */
#define SD_R1_ERR_MASK             0xFEF80000UL
#define SD_R1_READY_FOR_DATA       (1UL << 8)
#define SD_R1_STATE(r)             (((r) >> 9) & 0xFU)
#define SD_R1_STATE_TRAN           4U

/* Errors that end a command phase. */
#define SD_CMD_ERR_MASK \
    (SD_R1_ERR_MASK)

/* Errors that end a data phase. */
#define SD_DATA_ERR_MASK \
    (0x00000000UL)

/* HW errors that end a transfer. */
#define SD_HWERR_INHIBIT   0x10000000UL   /* CMD_START never cleared       */
#define SD_HWERR_ERR       0x20000000UL   /* a command or data error       */
#define SD_HWERR_TIMEOUT   0x30000000UL   /* no CMD_DONE, card silent      */
#define SD_HWERR_DMA       0x40000000UL   /* the DMA engine gave up        */

/* ------------------------------------------------------------------ */
/* Small helpers                                                       */
/* ------------------------------------------------------------------ */

#include <asm/mach/esp32p4.h>
#include <asm/mach/clock.h>

static inline uint32_t sdNow(void)
{
    return (uint32_t)P4_MTIME_LO;
}

/** True once \p ms milliseconds have passed since \p start. */
static inline bool sdTimedOut(uint32_t start, uint32_t ms)
{
    uint32_t cycles = ms * (get_sysclk_freq() / 1000UL);

    return (uint32_t)(sdNow() - start) > cycles;
}

/* ------------------------------------------------------------------ */
/* Stack device tags                                                   */
/* ------------------------------------------------------------------ */
/* Internal tags for the two layers of the stack.  The host owns the
 * controller (SDMMC0), the card owns the protocol state (SD0).  They are not
 * devtab ids in the YaOS sense: the host driver drives the hardware directly,
 * so these names are only used to tell the layers apart in code. */

#define SDMMC0		0	/* SDMMC host controller: slot 0 = microSD */
#define SD0		1	/* SD block device on the SDMMC0 bus        */

/* ------------------------------------------------------------------ */
/* Host controller (SDMMC0)                                            */
/* ------------------------------------------------------------------ */
/* The host layer is a driver too, but it is the lowest one: it owns the
 * pads, the clock tree, the command engine and the IDMAC, and it only speaks
 * to the card through the control ops above.  The card layer (device SD0, see
 * <drivers/sdblock.h>) drives it. */

/* Controller lifecycle. */
int sdmmcInit(void);				/* pads + controller, slot 0        */
int sdmmcOpen(void);				/* controller up?                    */
int sdmmcClose(void);				/* nothing to drop                   */

/* Mechanical ops the card layer needs.  Each mutating one takes the bus
 * lock itself. */
bool sdSetWidth(uint32_t width);
bool sdSetClock(uint8_t card_div);
bool sdSetClockSlot(uint32_t slot, uint8_t card_div);
bool sdSetClockSlotLive(uint32_t slot, uint8_t card_div);
bool sdSetClockSlotNoWait(uint32_t slot, uint8_t card_div);
bool sdControllerInit(void);
bool sdSendCmd(uint32_t idx, uint32_t arg, uint32_t resp, bool crc, uint32_t *r0);
bool sdSendCmdSlot(uint32_t slot, uint32_t idx, uint32_t arg, uint32_t resp, bool crc,
		   bool send_init, uint32_t *r0);
bool sdReadBlock(uint32_t lba);
bool sdWriteBlock(uint32_t lba);
void sdBlockCopyOut(void *dst, uint32_t bytes);
void sdBlockCopyIn(const void *src, uint32_t bytes);

/* Controller state, for diagnostics. */
extern uint32_t sd_hwerr;
extern uint32_t sd_clk_khz;
extern uint32_t sd_host_khz;
extern uint32_t sd_host_lba;
extern uint8_t sd_host_width;
extern bool sd_host_ready;
extern bool sd_host_hc;

/* One transaction on the controller: seek + move the blocks.  The card
 * layer serializes these operations. */
int sdmmcControl(int func, long arg1, long arg2);

#endif				/* _SDMMC_H_ */
