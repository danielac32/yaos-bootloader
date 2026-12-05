/*
 * sdblk.c - SD0 card device (microSD slot 0) for the ESP32-P4: card layer.
 *
 * Card side of the ESP32-P4 microSD stack: the CMD0 ... ACMD6 identification
 * sequence, the CID/CSD registers, the capacity decode and the card state the
 * SD0 device reports.
 *
 * Every hardware step goes through the SDMMC0 host device (<drivers/sdmmc.h>),
 * so this file never touches a register: commands are SDMMC_CTRL_CMD, the long
 * responses come back through SDMMC_CTRL_RESP, and the clock, the bus width
 * and the addressing mode are host settings the card chooses here.
 *
 * One lock (card, sdcardmon): the card itself, its cursor, its addressing
 * mode, its RCA and the multi-command sequences (ACMD41/CMD13 wait loops)
 * that only make sense if no other user of the card slips a command between
 * their steps.  Slot 1 (the ESP32-C6) is not used by this base image.
 */

#include <kernel/monitor.h>
#include <kernel/timer.h>
#include <kernel/waitqueue.h>
#include <error.h>
#include <string.h>
#include <asm/mach/clock.h>
#include <drivers/sdblock.h>
#include <drivers/sdmmc.h>

/* ------------------------------------------------------------------ */
/* Card lock                                                          */
/* ------------------------------------------------------------------ */

static monitor sdcardmon = MON_NMON;

void sdCardMonInit(void)
{
    if (MON_ISBAD(sdcardmon))
    {
        sdcardmon = moncreate();
    }
}

void sdCardLock(void)
{
    if (!MON_ISBAD(sdcardmon))
    {
        monlock(sdcardmon);
    }
}

void sdCardUnlock(void)
{
    if (!MON_ISBAD(sdcardmon))
    {
        monunlock(sdcardmon);
    }
}

/* ------------------------------------------------------------------ */
/* Card state                                                         */
/* ------------------------------------------------------------------ */

bool sd_present = false;
bool sd_hc = false;                 /* SDHC/SDXC (block addressed)     */
uint32_t sd_rca;
uint32_t sd_blocks;
uint8_t sd_width = 1;
uint32_t sd_ocr;
uint32_t sd_cid[4];
uint32_t sd_csd[4];
uint32_t sd_lba;                    /* cursor of the SD0 device        */
const char *sd_fail = "start";      /* stage a failed probe stopped at */

/* ------------------------------------------------------------------ */
/* Commands, through the host device                                  */
/* ------------------------------------------------------------------ */

#define SD_ID_FAIL(stage)   do { sd_fail = (stage); return false; } while (0)

/** One command on the card.  \p resp is 0, 1 (short) or 2 (long). */
static bool sdCmd(uint32_t idx, uint32_t arg, uint32_t resp, bool crc, uint32_t *r0)
{
    struct sdcmd cmd;

    cmd.arg = arg;
    cmd.r0 = 0;
    cmd.idx = (uint8_t)idx;
    cmd.resp = (uint8_t)resp;
    cmd.crc = crc ? 1 : 0;
    cmd.pad = 0;

    if (sdmmcControl(SDMMC_CTRL_CMD, (long)&cmd, 0) != 0)
    {
        return false;
    }
    if (NULL != r0)
    {
        *r0 = cmd.r0;
    }
    return true;
}

/** Command with a short response, checking the R1 error bits. */
static bool sdCmdR1(uint32_t idx, uint32_t arg, bool ignore_errors, uint32_t *r0)
{
    uint32_t r = 0;

    if (!sdCmd(idx, arg, 1, true, &r))
    {
        return false;
    }
    if ((r & SD_R1_ERR_MASK) != 0 && !ignore_errors)
    {
        return false;
    }
    if (NULL != r0)
    {
        *r0 = r;
    }
    return true;
}

/** CMD55 (<rca>) followed by an application command. */
static bool sdAppCmd(uint32_t idx, uint32_t arg, uint32_t resp, bool crc, uint32_t *r0)
{
    if (!sdCmd(SD_CMD55_APP_CMD, sd_rca << 16, 1, true, NULL))
    {
        return false;
    }
    return sdCmd(idx, arg, resp, crc, r0);
}

/** Copy the controller's long response out, as the card numbers it. */
static bool sdLongResponse(uint32_t *dst)
{
    return sdmmcControl(SDMMC_CTRL_RESP, (long)dst, 0) == 0;
}

/** Decode the captured CSD to work out how many 512 byte blocks the card holds. */
static bool sdDecodeCsd(void)
{
    uint32_t c3 = sd_csd[0];      /* CSD[127:96] */
    uint32_t c2 = sd_csd[1];      /* CSD[95:64]  */
    uint32_t c1 = sd_csd[2];      /* CSD[63:32]  */

    if (((c3 >> 30) & 0x3U) == 1U)
    {
        /* CSD version 2.0: (C_SIZE + 1) * 512 KiB, in 512 byte blocks. */
        uint32_t csize = ((c2 & 0x3FU) << 16) | ((c1 >> 16) & 0xFFFFU);

        sd_blocks = (csize + 1U) * 1024U;
    }
    else
    {
        /* CSD version 1.0: (C_SIZE+1) * 2^(C_SIZE_MULT+2) * 2^READ_BL_LEN
         * bytes, converted to 512 byte blocks:
         *   (C_SIZE+1) << (C_SIZE_MULT + READ_BL_LEN - 7) */
        uint32_t csize = ((c2 & 0x3FFU) << 2) | ((c1 >> 30) & 0x3U);
        uint32_t mult = (c1 >> 15) & 0x7U;
        uint32_t blen = (c2 >> 16) & 0xFU;
        uint32_t shift = mult + blen;

        if (shift < 7)
        {
            return false;
        }
        sd_blocks = (csize + 1U) << (shift - 7U);
    }
    return true;
}

/** The identification dance, from the probe clock to a selected card. */
static bool sdIdentifyInner(void)
{
    uint32_t r = 0;
    uint32_t t0;
    bool v2 = false;        /* card understands CMD8 (version 2.0) */

    sd_present = false;
    sd_hc = false;
    sd_rca = 0;
    sd_blocks = 0;
    sd_width = 1;

    if (sdmmcControl(SDMMC_CTRL_RATE, SDMMC_RATE_PROBE, 0) != 0)
    {
        sd_fail = "probe clock";
        return false;
    }
    /* Let the card see at least 74 clocks before the first command. */
    udelay(5000);

    /* CMD0: reset every card on the bus to the idle state. */
    if (!sdCmd(SD_CMD0_GO_IDLE, 0, 0, false, NULL))
    {
        sd_fail = "CMD0";
        return false;
    }
    udelay(2000);

    /* CMD8: voltage and pattern check.  It only exists on card version
     * 2, so its failure just means "version 1 card". */
    if (sdCmd(SD_CMD8_SEND_IF_COND, 0x1AA, 1, false, &r)
        && ((r & 0xFFFU) == 0x1AAU))
    {
        v2 = true;
    }

    /* ACMD41 until the card leaves its power-up busy state. */
    t0 = (uint32_t)P4_MTIME_LO;
    for (;;)
    {
        uint32_t arg = (v2 ? 0x40FF8000UL : 0x00FF8000UL);

        if (!sdAppCmd(SD_ACMD41_SEND_OP_COND, arg, 1, false, &r))
        {
            /* Naming whether CMD8 was understood too, because "no answer at
             * all" and "version 1 card" look the same from here. */
            sd_fail = v2 ? "ACMD41" : "ACMD41 (CMD8 unanswered)";
            return false;
        }
        if (r & (1UL << 31))
        {
            break;
        }
        if (sdTimedOut(t0, 2000))
        {
            sd_fail = "ACMD41 busy";
            return false;
        }
        udelay(10000);
    }
    sd_ocr = r;
    sd_hc = (r & (1UL << 30)) != 0;

    /* The host builds the address of every CMD17/CMD24: block numbers on
     * high capacity cards, byte offsets on the older ones. */
    if (sdmmcControl(SDMMC_CTRL_ADDRESSING, sd_hc ? 1 : 0, 0) != 0)
    {
        sd_fail = "addressing";
        return false;
    }

    /* CMD2 asks for the CID, CMD3 hands back the relative address. */
    if (!sdCmd(SD_CMD2_ALL_SEND_CID, 0, 2, false, NULL))
    {
        sd_fail = "CMD2";
        return false;
    }
    if (!sdLongResponse(sd_cid))
    {
        sd_fail = "CMD2 response";
        return false;
    }

    /* CMD3 hands back the address the card accepted.  Its response puts the
     * RCA in bits 31:16, which is where a plain R1 keeps its error bits, so the
     * response is read as data and not checked against SD_R1_ERR_MASK. */
    if (!sdCmd(SD_CMD3_SEND_RCA, 0, 1, true, &r))
    {
        sd_fail = "CMD3";
        return false;
    }
    sd_rca = (r >> 16) & 0xFFFFU;
    if (0 == sd_rca)
    {
        sd_fail = "CMD3 rca";
        return false;
    }

    /* While still in the identification state, read the CSD for the
     * capacity.  This has to happen before CMD7 selects the card. */
    if (!sdCmd(SD_CMD9_SEND_CSD, sd_rca << 16, 2, false, NULL))
    {
        sd_fail = "CMD9";
        return false;
    }
    if (!sdLongResponse(sd_csd))
    {
        sd_fail = "CMD9 response";
        return false;
    }
    if (!sdDecodeCsd())
    {
        sd_fail = "CSD";
        return false;
    }

    /* CMD7 selects the card, moving it to the transfer state. */
    if (!sdCmdR1(SD_CMD7_SELECT, sd_rca << 16, false, NULL))
    {
        sd_fail = "CMD7";
        return false;
    }

    /* Byte addressed cards take a block length of their own.  That can
     * only be done from the stand-by or transfer state, so it happens
     * here rather than during power up. */
    if (!sd_hc)
    {
        if (!sdCmdR1(SD_CMD16_SET_BLOCKLEN, SD_BLOCK_SIZE, false, NULL))
        {
            sd_fail = "CMD16";
            return false;
        }
    }

    /* ACMD6 only means something on version 2 cards. */
    if (v2)
    {
        if (!sdAppCmd(SD_ACMD6_SET_BUS_WIDTH, 2, 1, true, NULL))
        {
            sd_fail = "ACMD6";
            return false;
        }
        /* The card is on four data lines now, so DAT3 finally joins the
         * bus and the controller switches to the wide bus. */
        if (sdmmcControl(SDMMC_CTRL_WIDTH, 4, 0) != 0)
        {
            sd_fail = "bus width";
            return false;
        }
        sd_width = 4;
    }

    /* Up to the working clock now that the card is out of its slow
     * identification mode. */
    if (sdmmcControl(SDMMC_CTRL_RATE, SDMMC_RATE_WORK, 0) != 0)
    {
        sd_fail = "work clock";
        return false;
    }

    sdmmcControl(SDMMC_CTRL_SEEK, 0, 0);
    sd_lba = 0;
    sd_present = true;
    return true;
}

/**
 * Identify the card as one operation: no other card user may interleave a
 * command inside the sequence.  The card monitor is reentrant.
 */
bool sdIdentify(void)
{
    bool ok;

    sdCardLock();
    ok = sdIdentifyInner();
    sdCardUnlock();
    return ok;
}

/* ------------------------------------------------------------------ */
/* Host helpers                                                       */
/* ------------------------------------------------------------------ */

/** Move the controller cursor to \p lba and pull \p len bytes, under the bus
 *  lock.  Returns 0 on success, -1 on failure. */
static int sdTransfer(const void *buf, uint32_t lba, uint32_t len, bool write)
{
    uint32_t done = 0;

    if (sdmmcControl(SDMMC_CTRL_SEEK, (long)lba, 0) != 0)
    {
        return -1;
    }

    while (done < len)
    {
        uint32_t chunk = len - done;
        bool ok;

        if (chunk > SD_BLOCK_SIZE)
        {
            chunk = SD_BLOCK_SIZE;
        }

        if (write)
        {
            sdBlockCopyIn((const void *)((unsigned char *)buf + done), chunk);
            ok = sdWriteBlock(lba + done / SD_BLOCK_SIZE);
        }
        else
        {
            ok = sdReadBlock(lba + done / SD_BLOCK_SIZE);
            if (ok)
                sdBlockCopyOut((void *)((unsigned char *)buf + done), chunk);
        }

        if (!ok)
        {
            return -1;
        }

        done += chunk;
    }

    return 0;
}

/* ------------------------------------------------------------------ */
/* Block ops                                                          */
/* ------------------------------------------------------------------ */

int sdblkRead(void *buf, size_t len)
{
    uint32_t blocks;

    if (NULL == buf || 0 == len)
    {
        return -1;
    }

    blocks = ((uint32_t)len + SD_BLOCK_SIZE - 1) / SD_BLOCK_SIZE;
    sdCardLock();
    {
        int rc = sdTransfer(buf, sd_lba, (uint32_t)len, false);

        if (rc == 0)
        {
            sd_lba += blocks;
        }
            sdCardUnlock();
        return rc;
    }
}

int sdblkWrite(const void *buf, size_t len)
{
    uint32_t blocks;

    if (NULL == buf || 0 == len)
    {
        return -1;
    }

    blocks = ((uint32_t)len + SD_BLOCK_SIZE - 1) / SD_BLOCK_SIZE;
    sdCardLock();
    {
        int rc = sdTransfer(buf, sd_lba, (uint32_t)len, true);

        if (rc == 0)
        {
            sd_lba += blocks;
        }
            sdCardUnlock();
        return rc;
    }
}

int sdblkSeek(long offset)
{
    if (offset < 0)
    {
        return -1;
    }
    sdCardLock();
    sd_lba = (uint32_t)offset;
    sdCardUnlock();
    return 0;
}

/* ------------------------------------------------------------------ */
/* Control                                                            */
/* ------------------------------------------------------------------ */

int sdblkControl(int func, long arg1, long arg2)
{
    int rc;

    (void)arg2;

    sdCardLock();
    switch (func)
    {
    case SD_CTRL_PRESENT:
        rc = sd_present ? 0 : -1;
        break;

    case SD_CTRL_SEEK:
        if (arg1 < 0)
        {
            rc = -1;
            break;
        }
        sd_lba = (uint32_t)arg1;
        rc = 0;
        break;

    case SD_CTRL_BLOCKS:
        rc = (int)sd_blocks;
        break;

    case SD_CTRL_HIGHCAP:
        rc = sd_hc ? 0 : -1;
        break;

    case SD_CTRL_INFO:
    {
        struct sdinfo *info = (struct sdinfo *)arg1;

        if (NULL == info)
        {
            rc = -1;
            break;
        }
        info->blocks = sd_blocks;
        info->rca = (uint16_t)sd_rca;
        info->present = sd_present ? 1 : 0;
        info->highcap = sd_hc ? 1 : 0;
        info->bus_width = sd_width;
        info->card_clk_khz = 0;
        rc = 0;
        break;
    }

    case SD_CTRL_RESET:
        if (!sd_present)
        {
            rc = -1;
            break;
        }
        /* sdIdentify() takes the card lock itself. */
        rc = sdIdentify() ? 0 : -1;
        break;

    case SD_CTRL_OCR:
        rc = (int)sd_ocr;
        break;

    case SD_CTRL_CID:
    case SD_CTRL_CSD:
    {
        uint32_t *dst = (uint32_t *)arg1;
        const uint32_t *src = (SD_CTRL_CID == func) ? sd_cid : sd_csd;

        if (NULL == dst)
        {
            rc = -1;
            break;
        }
        memcpy((void *)dst, (const void *)src, 4 * sizeof(uint32_t));
        rc = 0;
        break;
    }

    default:
        rc = -1;
        break;
    }
    sdCardUnlock();
    return rc;
}

/* ------------------------------------------------------------------ */
/* Lifecycle                                                          */
/* ------------------------------------------------------------------ */

int sdblkInit(void)
{
    int blocks;

    /* The card is a shared resource from here on: FAT and any raw user
     * serialize on this monitor. */
    sdCardMonInit();

    if (sdmmcInit() != 0)
    {
        printk("[sd] sdmmcInit failed\n");
        return -1;
    }

    if (!sdIdentify())
    {
        printk("[sd] no card (hwerr 0x%08x, stage %s)\n", (unsigned long)sd_hwerr, sd_fail);
        return -1;
    }
    printk("[sd] identified: %d blocks\n", (unsigned long)sd_blocks);

    blocks = (int)sd_blocks;
    return (blocks > 0) ? blocks : -1;
}

int sdblkOpen(void)
{
    return sd_present ? 0 : -1;
}

int sdblkClose(void)
{
    /* The card stays selected and clocked; there is no per-open state to drop. */
    return 0;
}

/* ------------------------------------------------------------------ */
/* ------------------------------------------------------------------ */
/* Accessors                                                         */
/* ------------------------------------------------------------------ */

uint32_t sd_capacity_blocks(void)
{
    return sd_present ? sd_blocks : 0;
}

int sd_is_up(void)
{
    return sd_present ? 1 : 0;
}
