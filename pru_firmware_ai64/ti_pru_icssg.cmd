/* Local memory map for PRU0/PRU1 in ICSSG0 and ICSSG1 (TDA4VM / BeagleBone AI-64).
 * Shared RAM (0x00010000) is managed manually from rc_pru_layout.h and is not assigned here.
 */
MEMORY
{
    PAGE 0:
        PRU_IMEM : org = 0x00000000 len = 0x00004000
    PAGE 1:
        PRU_DMEM : org = 0x00000000 len = 0x00002000
}

SECTIONS
{
    .text:_c_int00* > 0x0, PAGE 0
    .text           > PRU_IMEM, PAGE 0
    .stack          > 0x0, PAGE 1
    .resource_table > 0x100, PAGE 1
    .bss            : align(8) > PRU_DMEM, PAGE 1
    .data           : align(8) > PRU_DMEM, PAGE 1
    .rodata         : align(8) > PRU_DMEM, PAGE 1
    .cinit          : align(8) > PRU_DMEM, PAGE 1
    .cio            : align(8) > PRU_DMEM, PAGE 1
    .switch         : align(8) > PRU_DMEM, PAGE 1
    .sysmem         : align(8) > PRU_DMEM, PAGE 1
    .rofardata      : align(8) > PRU_DMEM, PAGE 1
    .farbss         : align(8) > PRU_DMEM, PAGE 1
    .fardata        : align(8) > PRU_DMEM, PAGE 1
}
