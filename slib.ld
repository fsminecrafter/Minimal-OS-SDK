/* Shared libraries (.slib): code, constants and data on pages of their own,
 * so that slib.h can make the code unwritable and the data unexecutable. */
PHDRS
{
    text    PT_LOAD FLAGS(5);
    rodata  PT_LOAD FLAGS(4);
    data    PT_LOAD FLAGS(6);
    dynamic PT_DYNAMIC FLAGS(6);
}

SECTIONS
{
    . = 0x1000;                 /* address 0 is never a function */
    .text : { *(.text .text.*) *(.plt .plt.*) } :text

    . = ALIGN(4096);
    .hash : { *(.hash) } :rodata
    .dynsym : { *(.dynsym) } :rodata
    .dynstr : { *(.dynstr) } :rodata
    .rela.dyn : { *(.rela.*) } :rodata
    .rodata : { *(.rodata .rodata.*) } :rodata

    . = ALIGN(4096);
    .init_array : {
        KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*)))
        KEEP(*(.init_array))
    } :data
    .dynamic : { *(.dynamic) } :data :dynamic
    .data : { *(.data .data.*) *(.got .got.*) } :data
    .bss : { *(.bss .bss.*) *(COMMON) } :data

    /DISCARD/ : { *(.comment) *(.eh_frame) *(.note.*) *(.gnu.version*) }
}
