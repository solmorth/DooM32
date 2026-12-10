ENTRY(_start)
MEMORY { RAM (rwx) : ORIGIN = 0x00010000, LENGTH = 0x47000 }	/* 4 KB left for the stack below 0x58000 */
SECTIONS {
    .entry : { KEEP(*(.entry)) . = 0x100; } > RAM	/* sent as is: see start.S */
    .text : { *(.text*) *(.rodata*) } > RAM
    .data : { *(.data* .sdata*) . = ALIGN(4); __image_end = .; } > RAM
    .bss  : { . = ALIGN(4); __bss_start = .; *(.bss* .sbss* COMMON) . = ALIGN(4); __bss_end = .; } > RAM
    .ctors : { __ctors = .; KEEP(*(.ctors* .init_array*)) __ctors_end = .; } > RAM
}
ASSERT(__ctors == __ctors_end, "nothing runs static constructors here")
