/*
  N6Pilot linker script: STM32N6 image that runs from internal SRAM.

  The image is loaded by the boot ROM (serial boot over UART/USB, or flash
  boot of an FSBL image) or by a debugger (dev boot) into AXISRAM2 and runs
  there. The ROM expects the code after a 1 KB header at 0x34180000, hence
  0x34180400. The image (code, constants, .data initial values) fills the
  rest of AXISRAM2 except the stack; variables live in AXISRAM1, which
  Reset_Handler switches on first. Large buffers live in NPU SRAM and
  external PSRAM (NOLOAD).

  AXISRAM3..6 and PSRAM are powered / mapped by HALN6::system_init().

  Shared with a Neural-ART network (see Tools/model/mpools/n6pilot_n6570dk.mpool):
    NPURAM      the network's activations when the Neural-ART backend is
                built; the application then must not place data here
    EXTRAM      the lower 16 MiB; the network may use the upper 16 MiB
    0x70380000  network weights in the NOR flash (memory-mapped)

  NORX (0x70200000, 1.5 MiB below the weights) holds read-only data that is
  too big for the RAM image: the Neural-ART epoch-controller command blobs
  and anything placed in the .norx section. The build writes it to
  <app>_nor.hex, programmed over ST-LINK like the weights
  (uploader_n6.py --flash-weights). It reads only once system_init() has
  memory-mapped the NOR flash.
*/

MEMORY
{
    CODE   (rx)  : ORIGIN = 0x34180400, LENGTH = 479K     /* AXISRAM2: the image the ROM loads */
    STACK  (rw)  : ORIGIN = 0x341F8000, LENGTH = 32K      /* AXISRAM2, top         */
    RAM    (rwx) : ORIGIN = 0x34080000, LENGTH = 512K     /* AXISRAM1: data, bss, heap */
    NPURAM (rw)  : ORIGIN = 0x34200000, LENGTH = 1792K    /* AXISRAM3..6 (NPU)     */
    EXTRAM (rw)  : ORIGIN = 0x90000000, LENGTH = 16M      /* XSPI1 PSRAM, lower half */
    NORX   (r)   : ORIGIN = 0x70200000, LENGTH = 1536K    /* XSPI2 NOR, memory-mapped */
}

ENTRY(Reset_Handler)

__stack_size__ = LENGTH(STACK);

SECTIONS
{
    .isr_vector :
    {
        . = ALIGN(1024);
        __vectors_start__ = .;
        KEEP(*(.isr_vector))
    } > CODE

    .norx :
    {
        __norx_start__ = .;
        *(.rodata._ec_blob_*)
        *(.norx .norx.*)
        . = ALIGN(4);
        __norx_end__ = .;
    } > NORX

    .text :
    {
        *(.text .text.*)
        *(.rodata .rodata.*)
        KEEP(*(.init))
        KEEP(*(.fini))
        . = ALIGN(4);
    } > CODE

    .ARM.exidx :
    {
        *(.ARM.exidx* .gnu.linkonce.armexidx.*)
    } > CODE

    .init_array :
    {
        . = ALIGN(4);
        __preinit_array_start = .;
        KEEP(*(.preinit_array))
        __preinit_array_end = .;
        __init_array_start = .;
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array))
        __init_array_end = .;
    } > CODE

    .data :
    {
        . = ALIGN(4);
        __data_start__ = .;
        *(.data .data.*)
        . = ALIGN(4);
        __data_end__ = .;
    } > RAM AT > CODE
    __data_load__ = LOADADDR(.data);

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        __bss_start__ = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end__ = .;
    } > RAM

    /* not cached (MPU region from system_init): DMA descriptors / buffers */
    .nocache (NOLOAD) :
    {
        . = ALIGN(32);
        __nocache_start__ = .;
        *(.nocache .nocache.*)
        . = ALIGN(32);
        __nocache_end__ = .;
    } > RAM
    /* small heap for newlib internals only; N6Pilot code does not allocate */
    .heap (NOLOAD) :
    {
        . = ALIGN(8);
        end = .;
        __heap_start__ = .;
        . = ORIGIN(RAM) + LENGTH(RAM);
        __heap_end__ = .;
    } > RAM

    .stack (NOLOAD) :
    {
        . = ALIGN(8);
        __stack_bottom__ = .;
        . += __stack_size__;
        __stack_top__ = .;
    } > STACK

    .npu_ram (NOLOAD) :
    {
        . = ALIGN(32);
        __npu_ram_start__ = .;
        *(.npu_ram .npu_ram.*)
        __npu_ram_end__ = .;
    } > NPURAM

    .ext_ram (NOLOAD) :
    {
        . = ALIGN(32);
        __ext_ram_start__ = .;
        *(.ext_ram .ext_ram.*)
        __ext_ram_end__ = .;
    } > EXTRAM

    /* PSRAM that bus masters own (video encoder buffers): non-cacheable via the MPU */
    .ext_nocache (NOLOAD) :
    {
        . = ALIGN(32);
        __ext_nocache_start__ = .;
        *(.ext_nocache .ext_nocache.*)
        . = ALIGN(32);
        __ext_nocache_end__ = .;
    } > EXTRAM

    ASSERT(__heap_end__ - __heap_start__ >= 4K, "not enough RAM left for the heap")
}
