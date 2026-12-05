ENTRY(_start)

MEMORY
{
    /* XIP flash: kernel slot at 0x5000, mapped at 0x40005000 by MMU/cache (same as Xinu) */
    FLASH(rx)     : ORIGIN = 0x40005000, LENGTH = 31M
    /* PSRAM: the SBL maps it, but YaOS (a minimal bootloader) no longer
     * allocates from it.  Kept in the map only so the linker symbols exist. */
    RAM(rwx)      : ORIGIN = 0x48000000, LENGTH = 32M - 32K
    /* Internal L2MEM for kernel data/bss/stacks/heap */
    HP_L2MEM(rwx) : ORIGIN = 0x4FF00000, LENGTH = 768K
}

/* ------------------------------------------------------------------ *
 * ESP32-P4 mask-ROM entry points (fixed addresses, valid on ECO7).
 *
 * These are the same addresses the Xinu SBL and the reference P4
 * bootloader use.  The flash offsets passed to the spiflash calls are
 * PHYSICAL (0-based); the XIP view is 0x40000000 + offset.
 *
 * They are linker symbols, not functions: the linker emits a long call
 * (auipc + jalr) straight into the mask ROM, so no ROM library is linked.
 * ------------------------------------------------------------------ */
esp_rom_spiflash_unlock       = 0x4fc0015c;
esp_rom_spiflash_erase_sector = 0x4fc0014c;
esp_rom_spiflash_erase_block  = 0x4fc00150;
esp_rom_spiflash_write        = 0x4fc00154;
esp_rom_spiflash_read         = 0x4fc00158;
esp_rom_spiflash_config_param = 0x4fc00168;

/* Cache maintenance (needed while the external-memory cache is parked). */
Cache_WriteBack_All           = 0x4fc00414;
Cache_Invalidate_Addr         = 0x4fc003e4;
Cache_Suspend_L2_Cache        = 0x4fc00508;
Cache_Resume_L2_Cache         = 0x4fc0050c;
