MEMORY
{
  FLASH (rx) : ORIGIN = 0x0, LENGTH = 64K
/*^ definition.label */
}

heap_size = 0x800;
/* <- definition.variable */

SECTIONS
{
  .text : { *(.text) } > FLASH
/*^ definition.section */
/*                       ^ reference.label */
  .data :
  {
    PROVIDE(heap_start = .);
/*          ^ definition.variable */
  }
}

ENTRY(reset_handler)

.ramfunc : { *(.ramfunc*) } > FLASH
/* <- definition.section */

HIDDEN(stack_top = 0x20000);
/*     ^ definition.variable */
