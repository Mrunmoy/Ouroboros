MEMORY
{
    FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 2048K
    DTCM (rw) : ORIGIN = 0x20000000, LENGTH = 128K
    AXI (rw)  : ORIGIN = 0x24000000, LENGTH = 512K
}

ENTRY(reset_handler)

SECTIONS
{
    .isr_vector :
    {
        KEEP(*(.isr_vector))
    } > FLASH

    .text :
    {
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
    } > FLASH

    .init_array :
    {
        _init_array_start = .;
        KEEP(*(.init_array*))
        _init_array_end = .;
    } > FLASH

    .data :
    {
        _sidata = LOADADDR(.data);
        _sdata = .;
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > DTCM AT > FLASH

    .bss :
    {
        _sbss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > DTCM

    .dma_axi (NOLOAD) :
    {
        . = ALIGN(32);
        _sdma = .;
        *(.dma_axi)
        *(.dma_axi*)
        . = ALIGN(32);
        _edma = .;
    } > AXI

    .stack (NOLOAD) :
    {
        . = ALIGN(8);
        _sstack = .;
        . = . + 8K;
        _estack = .;
    } > DTCM
}
