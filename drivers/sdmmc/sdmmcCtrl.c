/*
 * sdmmcCtrl.c - control dispatcher of the SDMMC0 host (SDMMC device).
 *
 * These are the mechanical operations the card layer needs: set the card
 * clock, set the bus width, send a raw command and read back its response,
 * declare how the card is addressed, move the host cursor and report what
 * the controller is doing.  The card layer serializes these operations.
 *
 * Embedded YaOS on ESP32-P4, ported from the Xinu ESP32-P4 driver.
 */

#include <drivers/sdmmc.h>
#include "sdhost.h"

int sdmmcInit(void)
{
    sdPadsInit();
    if (!sdControllerInit())
    {
        return -1;
    }
    return 0;
}

int sdmmcOpen(void)
{
    return sd_host_ready ? 0 : -1;
}

int sdmmcClose(void)
{
    return 0;
}

/** Map a symbolic rate to this slot's CLKDIV divider. */
static bool sdmmcSetRate(long rate)
{
    uint8_t div;
    bool ok;

    switch (rate)
    {
    case SDMMC_RATE_PROBE:
        div = (uint8_t)SD_CARD_DIV_PROBE;
        break;
    case SDMMC_RATE_WORK:
        div = (uint8_t)SD_CARD_DIV_WORK;
        break;
    default:
        return false;
    }

    ok = sdSetClock(div);
    return ok;
}

int sdmmcControl(int func, long arg1, long arg2)
{
    (void)arg2;

    if (!sd_host_ready)
    {
        return -1; /* error: controller not up */
    }

    switch (func)
    {
    case SDMMC_CTRL_SEEK:
        if (arg1 < 0)
        {
            return -1;
        }
        sd_host_lba = (uint32_t)arg1;
        return 0;

    case SDMMC_CTRL_RATE:
        return sdmmcSetRate(arg1) ? 0 : -1;

    case SDMMC_CTRL_WIDTH:
    {
        bool ok;

            ok = sdSetWidth((uint32_t)arg1);
            return ok ? 0 : -1;
    }

    case SDMMC_CTRL_CMD:
    {
        struct sdcmd *cmd = (struct sdcmd *)arg1;
        uint32_t r = 0;
        bool ok;

        if (NULL == cmd)
        {
            return -1;
        }
            ok = sdSendCmd(cmd->idx, cmd->arg, cmd->resp, cmd->crc != 0, &r);
            if (!ok)
        {
            return -1;
        }
        cmd->r0 = r;
        return 0;
    }

    case SDMMC_CTRL_RESP:
    {
        uint32_t *dst = (uint32_t *)arg1;

        if (NULL == dst)
        {
            return -1;
        }
            sdLongResp(dst);
            return 0;
    }

    case SDMMC_CTRL_ADDRESSING:
        sd_host_hc = (arg1 != 0);
        return 0;

    case SDMMC_CTRL_INFO:
    {
        struct sdmmcinfo *info = (struct sdmmcinfo *)arg1;

        if (NULL == info)
        {
            return -1;
        }
        info->host_khz = (uint32_t)(SD_HOST_HZ / 1000UL);
        info->card_khz = sd_clk_khz;
        info->width = sd_host_width;
        info->ready = sd_host_ready ? 1 : 0;
        info->reserved[0] = 0;
        info->reserved[1] = 0;
        return 0;
    }

    default:
        return -1;
    }
}
