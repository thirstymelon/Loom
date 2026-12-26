ENTRY(_start)
SECTIONS {
    . = 0x40080000;
    .text.boot : { KEEP(*(.text.boot)) }
    .vectors ALIGN(2048) : { KEEP(*(.vectors)) }
    .text : { *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss*)
        __bss_end = .;
    }
    . = ALIGN(4096);
    . += 0x10000;
    _stack_top = .;
}
