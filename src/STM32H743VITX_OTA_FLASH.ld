/*
  STM32H743VITX_OTA_FLASH.ld - Application linker script for Fail-Safe OTA

  Bank 1 S0     : 0x08000000 - 0x0801FFFF (128 KB) Bootloader (immutable)
  Bank 1 S1-S4  : 0x08020000 - 0x0809FFFF (512 KB) Active App Slot (A)
  Bank 1 S5     : 0x080A0000 - 0x080BFFFF (128 KB) OTA Metadata Log
  Bank 1 S6     : 0x080C0000 - 0x080DFFFF (128 KB) NVS Backup
  Bank 1 S7-B2S2: 0x080E0000 - 0x0815FFFF (512 KB) Rollback Backup Slot (C)
  Bank 2 S3-S6  : 0x08160000 - 0x081DFFFF (512 KB) OTA Staging Slot (B)
  Bank 2 S7     : 0x081E0000 - 0x081FFFFF (128 KB) NVS Primary (EEPROM_EMUL - unchanged)
*/

ENTRY(Reset_Handler)

_estack = ORIGIN(RAM_D1) + LENGTH(RAM_D1);
_Min_Heap_Size = 0x20000 ;
_Min_Stack_Size = 0x3000 ;

MEMORY
{
  FLASH (rx)        : ORIGIN = 0x08020000, LENGTH = 512K
  EEPROM_EMUL (xrw) : ORIGIN = 0x081E0000, LENGTH = 128K
  DTCMRAM (xrw)     : ORIGIN = 0x20000000, LENGTH = 128K
  RAM_D1_DMA (xrw)  : ORIGIN = 0x24000000, LENGTH = 64K
  RAM_D1 (xrw)      : ORIGIN = 0x24010000, LENGTH = 512K - LENGTH(RAM_D1_DMA)
  RAM_D2 (xrw)      : ORIGIN = 0x30000000, LENGTH = 288K
  RAM_D3 (xrw)      : ORIGIN = 0x38000000, LENGTH = 64K
  ITCMRAM (xrw)     : ORIGIN = 0x00000000, LENGTH = 64K
}

_EEPROM_Emul_Start = ORIGIN(EEPROM_EMUL);

SECTIONS
{
  .isr_vector :
  {
    . = ALIGN(4);
    KEEP(*(.isr_vector))
    . = ALIGN(4);
  } >FLASH

  .text :
  {
    . = ALIGN(4);
    *(.text)
    *(.text*)
    *(.glue_7)
    *(.glue_7t)
    *(.eh_frame)

    KEEP (*(.init))
    KEEP (*(.fini))

    . = ALIGN(4);
    _etext = .;
  } >FLASH

  .rodata :
  {
    . = ALIGN(4);
    *(.rodata)
    *(.rodata*)
    . = ALIGN(4);
  } >FLASH

  .ARM.extab   : { *(.ARM.extab* .gnu.linkonce.armextab.*) } >FLASH
  .ARM : {
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
  } >FLASH

  .preinit_array     :
  {
    PROVIDE_HIDDEN (__preinit_array_start = .);
    KEEP (*(.preinit_array*))
    PROVIDE_HIDDEN (__preinit_array_end = .);
  } >FLASH

  .init_array :
  {
    PROVIDE_HIDDEN (__init_array_start = .);
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array*))
    PROVIDE_HIDDEN (__init_array_end = .);
  } >FLASH

  .fini_array :
  {
    PROVIDE_HIDDEN (__fini_array_start = .);
    KEEP (*(SORT(.fini_array.*)))
    KEEP (*(.fini_array*))
    PROVIDE_HIDDEN (__fini_array_end = .);
  } >FLASH

  _sidata = LOADADDR(.data);

  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data)
    *(.data*)
    *(.RamFunc)
    *(.RamFunc*)

    . = ALIGN(4);
    _edata = .;
  } >RAM_D1 AT> FLASH

  . = ALIGN(4);
  .bss :
  {
    _sbss = .;
    __bss_start__ = _sbss;
    *(.bss)
    *(.bss*)
    *(COMMON)

    . = ALIGN(4);
    _ebss = .;
    __bss_end__ = _ebss;
  } >RAM_D1

  ._user_heap_stack :
  {
    . = ALIGN(8);
    PROVIDE ( end = . );
    PROVIDE ( _end = . );
    . = . + _Min_Heap_Size;
    . = . + _Min_Stack_Size;
    . = ALIGN(8);
  } >RAM_D1

  .dma_buffers (NOLOAD) : {
    . = ABSOLUTE(0x24000000);
    *(.Tx_HeapSection)

    . = ABSOLUTE(0x24008000);
    *(.Rx_PoolSection)

    . = ABSOLUTE(0x2400C000);
    *(.RxDecripSection)
    . = ABSOLUTE(0x2400C200);
    *(.TxDecripSection)
  } >RAM_D1_DMA AT> FLASH

  .dtcmdata (NOLOAD) :
  {
    . = ALIGN(4);
  } >DTCMRAM

  _siitcmram = LOADADDR(.itcmram);
  .itcmram :
  {
    . = ALIGN(4);
    _sitcmram = .;
    *(.itcmram)
    *(.itcmram*)
    . = ALIGN(4);
    _eitcmram = .;
  } >ITCMRAM AT> FLASH

  /DISCARD/ :
  {
    libc.a ( * )
    libm.a ( * )
    libgcc.a ( * )
  }

  .ARM.attributes 0 : { *(.ARM.attributes) }
}
