ENTRY(_image_start)

SECTIONS
{
    /* Inside verified unreserved System RAM 0x98500000..0xB71FFFFF on Pixel 7a (lynx) */
    . = 0xA0000000;
    _image_start = .;

    .text.boot : ALIGN(4096) {
        KEEP(*(.text.boot))
    }

    .text : ALIGN(16) {
        *(.text .text.*)
    }

    .rodata : ALIGN(16) {
        *(.rodata .rodata.*)
    }

    .data : ALIGN(16) {
        *(.data .data.*)
    }

    . = ALIGN(16);
    _copy_end = .;

    .bss.pagetables (NOLOAD) : ALIGN(4096) {
        _bss_start = .;
        *(.bss.pagetables)
    }

    .bss (NOLOAD) : ALIGN(16) {
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(16);
        _bss_end = .;
    }

    . = ALIGN(4096);
    _stack_bottom = .;
    . += 0x20000; /* 128 KiB stack */
    _stack_top = .;

    . = ALIGN(4096);
    _image_end = .;

    /DISCARD/ : {
        *(.eh_frame*)
        *(.comment*)
        *(.note*)
    }
}
