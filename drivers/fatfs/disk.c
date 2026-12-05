/**
 * @file disk.c
 *
 * Sector glue between fat_filelib and the microSD card device.  The library
 * asks for a run of 512-byte sectors; this file walks the run one sector at a
 * time, placing the card cursor with SD_CTRL_SEEK and moving the block with
 * the card layer's read()/write().  Nothing here touches SDMMC registers: the
 * card device and the host device below it own the bus, and the FAT lock the
 * `fat` device installs around every fl_* call keeps two logical operations
 * from interleaving their seek/transfer pairs.
 */

#include <stdint.h>
#include <drivers/sdblock.h>

#include "disk.h"
#include "fat_filelib.h"

/**
 * Hook the FAT library to the card and read the volume's BPB.
 *
 * The library keeps the callbacks and the partition geometry; the locks are
 * already installed by the `fat` device.  Formatting is the device's
 * decision, not this glue's.
 *
 * @return FAT_INIT_OK on success, a negative FAT_INIT_* code otherwise
 */
int fatfs_mount(void)
{
    fl_init();
    return fl_attach_media(sd_readsector, sd_writesector);
}

/**
 * Open the card and report its size.
 * @return number of 512-byte sectors, or 0 if there is no usable card
 */
int sd_init(void)
{
    if (sdblkOpen() != 0)
    {
        return 0;
    }
    return (int)sd_blocks;
}

/**
 * Read @p sector_count sectors starting at @p sector into @p buffer.
 * @return 1 on success, 0 on failure (the library's convention)
 */
int sd_readsector(uint32 sector, uint8 *buffer, uint32 sector_count)
{
    uint32 bytes = sector_count * FAT_SECTOR_SIZE;
    int rc;

    if (NULL == buffer || 0 == sector_count)
    {
        return 0;
    }

    rc = sdblkSeek((long)sector);
    if (rc != 0)
    {
        return 0;
    }
    rc = sdblkRead(buffer, (size_t)bytes);
    return (rc == 0) ? 1 : 0;
}

/**
 * Write @p sector_count sectors starting at @p sector from @p buffer.
 * @return 1 on success, 0 on failure (the library's convention)
 */
int sd_writesector(uint32 sector, uint8 *buffer, uint32 sector_count)
{
    uint32 bytes = sector_count * FAT_SECTOR_SIZE;
    int rc;

    if (NULL == buffer || 0 == sector_count)
    {
        return 0;
    }

    rc = sdblkSeek((long)sector);
    if (rc != 0)
    {
        return 0;
    }
    rc = sdblkWrite(buffer, (size_t)bytes);
    return (rc == 0) ? 1 : 0;
}
