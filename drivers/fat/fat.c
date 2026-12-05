/*
 * fat.c - FAT volume on the microSD card (SDMMC slot 0).
 *
 * The device mounts the FAT library (fatfs/) at boot and owns the library's
 * reentrant monitor; the sectors themselves travel through the SD0 card
 * device, so this layer never touches SDMMC registers.  Users move files with
 * the library (fl_*) and ask this device for state and for the destructive
 * volume operations (format), which need the library monitor held across more
 * than one library call.
 *
 * Embedded YaOS on ESP32-P4, ported from the Xinu ESP32-P4 driver.
 */

#include <kernel/monitor.h>
#include <error.h>
#include <drivers/fat.h>
#include <drivers/sdblock.h>

#include "fat_filelib.h"
#include "disk.h"

static monitor fatmon = MON_NMON;
bool fat_mounted = false;

/** Lock hook handed to the library: no-op until the monitor exists. */
static void fatlib_lock(void)
{
    if (!MON_ISBAD(fatmon))
    {
        monlock(fatmon);
    }
}

/** Unlock hook handed to the library. */
static void fatlib_unlock(void)
{
    if (!MON_ISBAD(fatmon))
    {
        monunlock(fatmon);
    }
}

void fatLibLock(void)
{
    if (!MON_ISBAD(fatmon))
    {
        monlock(fatmon);
    }
}

void fatLibUnlock(void)
{
    if (!MON_ISBAD(fatmon))
    {
        monunlock(fatmon);
    }
}

bool fatMounted(void)
{
    return fat_mounted;
}

int fatInit(void)
{
    long blocks;

    if (fat_mounted)
        return 0;

    if (MON_ISBAD(fatmon))
        fatmon = moncreate();
    if (MON_ISBAD(fatmon))
    {
        printk("[fat] no monitor for the FAT library\n");
        return -1;
    }
    fl_attach_locks(fatlib_lock, fatlib_unlock);

    blocks = (long)sdblkInit();
    if (blocks <= 0)
    {
        printk("[fat] microSD not available\n");
        return -1;
    }

    if (FAT_INIT_OK != fatfs_mount())
    {
        printk("[fat] no FAT volume, formatting the card...\n");
        if (fatFormat(NULL) != 0)
        {
            printk("[fat] format failed\n");
            return -1;
        }
    }

    fat_mounted = true;
    printk("[fat] volume mounted: %d blocks of 512 B (%d MiB)\n",
            (unsigned long)blocks, (unsigned long)(blocks / 2048UL));
    return 0;
}

/**
 * Erase the card and build a fresh FAT32 volume over all of it.
 *
 * The library walks the new FAT one sector at a time, so a large card takes a
 * while; the library monitor is held for that whole time, which is what keeps
 * another thread from reading a half-written volume.
 */
int fatFormat(const char *label)
{
    long blocks;
    bool ok;

    blocks = (long)sdblkControl(SD_CTRL_BLOCKS, 0, 0);
    if (blocks <= 0)
    {
        printk("[fat] format: no microSD card\n");
        return -1;
    }

    if (NULL == label || '\0' == *label)
    {
        label = FAT_DEFAULT_LABEL;
    }

    fatLibLock();
    ok = fl_format((uint32)blocks, label) && FAT_INIT_OK == fatfs_mount();
    fatLibUnlock();

    fat_mounted = ok;
    if (!ok)
    {
        printk("[fat] format of %d blocks failed\n", (unsigned long)blocks);
        return -1;
    }

    printk("[fat] formatted %d blocks (%d MiB) as FAT32, label \"%s\"\n",
            (unsigned long)blocks, (unsigned long)(blocks / 2048UL), label);
    return 0;
}

int fatControl(int func, long arg1, long arg2)
{
    (void)arg2;

    switch (func)
    {
    case FAT_CTRL_MOUNTED:
        return fatMounted() ? 1 : 0;

    case FAT_CTRL_BLOCKS:
        return sdblkControl(SD_CTRL_BLOCKS, 0, 0);

    case FAT_CTRL_FORMAT:
        return fatFormat((const char *)arg1);

    default:
        return -1;
    }
}
