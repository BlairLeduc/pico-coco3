/* hd6309.c — Hitachi HD6309E interpreter (design.md §6).
 *
 * mc6809.c built a second time with COCO3_HD6309 set: hd6309_run,
 * hd6309_step and hd6309_reset, over the same mc6809_t. What the two
 * CPUs share (the lines, init) is built once, in mc6809.c's own build.
 */
#define COCO3_HD6309 1
/* The 128 KB control build leaves this interpreter, its tables and its
 * slow path in flash: its guest RAM takes the SRAM they would need, and it
 * is the MC6809's control (design.md §6 M8). */
#if PICO_COCO3_HD6309_FLASH
#undef PICO_COCO3_RAM_TIER
#define PICO_COCO3_RAM_TIER 0
#endif
#include "mc6809.c"
