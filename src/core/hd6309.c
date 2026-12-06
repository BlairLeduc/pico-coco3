/* hd6309.c — Hitachi HD6309E interpreter (design.md §6).
 *
 * mc6809.c built a second time with COCO3_HD6309 set: hd6309_run,
 * hd6309_step and hd6309_reset, over the same mc6809_t. What the two
 * CPUs share (the lines, init) is built once, in mc6809.c's own build.
 */
#define COCO3_HD6309 1
#include "mc6809.c"
