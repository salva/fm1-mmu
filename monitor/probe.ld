MEMORY { SLOT (rwx) : ORIGIN = 0x01c20000, LENGTH = 128K }
SECTIONS {
    .probe : {
        KEEP(*(.entry))
        *(.text*) *(.rodata*) *(.data*) *(.sdata*)
        . = ALIGN(4);
    } > SLOT
    .bss (NOLOAD) : { *(.bss*) *(.sbss*) *(COMMON) } > SLOT
    /DISCARD/ : { *(.comment) *(.note*) }
}
