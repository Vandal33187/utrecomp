SECTIONS
{
    . = 0x81000000;
    .text : { *(.text .text.*) }
    .recomp_patch : { *(.recomp_patch) }
    .rodata : { *(.rodata .rodata.*) }
    .data : { *(.data .data.*) }
    .bss (NOLOAD) : { *(.bss .bss.* COMMON) }
    /DISCARD/ : { *(.MIPS.abiflags) *(.reginfo) *(.pdr) *(.comment) *(.eh_frame) }
}
