OUTPUT_FORMAT("elf32-littleriscv", "elf32-littleriscv", "elf32-littleriscv")
OUTPUT_ARCH(riscv)

#undef LOADADDR

resched = sys_schedule;
systick = systick64;

PROVIDE(_rom_start   = ORIGIN(FLASH));
PROVIDE(_rom_size    = LENGTH(FLASH));
PROVIDE(_ram_start   = ORIGIN(HP_L2MEM));
PROVIDE(_ram_size    = LENGTH(HP_L2MEM));
/* Keep top 4KB for ECO5 ROM data (spiflash/cache pointers near 0x4FFC0000). */
PROVIDE(_ram_end     = ORIGIN(HP_L2MEM) + LENGTH(HP_L2MEM) - 0x1000);
/* Heap, task stacks, malloc() and ramfs live in PSRAM.  The kernel image,
 * .l2reserve and the boot stack stay in HP_L2MEM. */
PROVIDE(_psram_start = ORIGIN(RAM));
PROVIDE(_psram_size  = LENGTH(RAM));
PROVIDE(_psram_end   = ORIGIN(RAM) + LENGTH(RAM));

SECTIONS
{
    .text ORIGIN(FLASH) :
    {
        KEEP(*(.init))
        KEEP(*(.text.start))

        . = ALIGN(4);
        *(.text.init)

        . = ALIGN(4);
        _init_func_list = .;
        *(.text.init.0)
        *(.text.init.1)
        *(.text.init.2)
        *(.text.init.*)
        LONG(0);

        . = ALIGN(4);
        *(.text .text.*)

        . = ALIGN(4);
        *(.rodata .rodata.* .srodata .srodata.*)

        . = ALIGN(4);
        _driver_list = .;
        *(.driver_list)
        LONG(0);

        . = ALIGN(4);
        _device_list = .;
        *(.device_list)
        LONG(0);

        . = ALIGN(4);
        _shell_cmdlist = .;
        *(.shell_cmdlist)
        LONG(0);

        . = ALIGN(4);
        _etext = .;
    } > FLASH

    /* Reserva L2MEM como Xinu: primeras 128KB usadas por cache L2 */
    .l2reserve (NOLOAD) : ALIGN(4096)
    {
        _l2reserve = .;
        . = . + 0x20000;
    } > HP_L2MEM

    /* SD DMA pages.  Placed above the L2-cache reserve, where the direct
     * alias (+0x40000000, i.e. 0x8FF...) is valid: the CPU touches them
     * uncached, the IDMAC gets the physical address.  YaOS no longer needs
     * PSRAM for this. */
    .sdshare (NOLOAD) : ALIGN(4096)
    {
        _sd_desc_page = .;
        . = . + 4096;
        _sd_block_page = .;
        . = . + 4096;
    } > HP_L2MEM

    /* Code that runs with the external-memory cache suspended (flash
     * erase/write/read).  Copied to L2MEM by startup.S. */
    .l2text : ALIGN(4)
    {
        _l2text = .;
        *(.l2text .l2text.*)
        . = ALIGN(4);
        _el2text = .;
    } > HP_L2MEM AT > FLASH
    _l2text_loadaddr = LOADADDR(.l2text);

    .data : ALIGN(4)
    {
        _data = .;
        __global_pointer$ = . + 0x800;
        *(.sdata .sdata.* .sdata2 .sdata2.*)
        *(.data .data.*)

        . = ALIGN(4);
        _user_task_list = .;
        *(.user_task_list)
        LONG(0);

        . = ALIGN(4);
        _edata = .;
    } > HP_L2MEM AT > FLASH

    _data_loadaddr = LOADADDR(.data);

    .bss (NOLOAD) : ALIGN(4)
    {
        _bss = .;
        *(.sbss .sbss.* .scommon)
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > HP_L2MEM

    /* Stack top at end of L2MEM */
    /* Reserve top 4KB of L2MEM for ROM data (ECO5 spiflash/cache pointers
     * live at 0x4FFBFFxx..0x4FFC0000) and keep boot stack below it. */
    _stack_top = ORIGIN(HP_L2MEM) + LENGTH(HP_L2MEM) - 0x1000;

    /DISCARD/ :
    {
        *(.eh_frame .eh_frame_hdr)
        *(.comment)
    }
}
