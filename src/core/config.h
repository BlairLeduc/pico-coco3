/* config.h — every fixed capacity in the emulator, in one place
 * (CoCo §6, EL §2.1).
 *
 * Nothing in src/core/ allocates; every buffer is sized from a constant
 * here, so the SRAM budget is a link-time fact.
 *
 * A guest fact becomes a #define only once it is settled (design.md §7).
 * The skeleton holds only the CPU's address space; the GIME's pages, the
 * RAM sizes, the field and the picture arrive with the milestones that
 * settle them (design.md §6).
 *
 * Guest addresses are written $XXXX in comments and 0x in code.
 */
#ifndef PICO_COCO3_CONFIG_H
#define PICO_COCO3_CONFIG_H

/* ---- The CPU's address space and the page table (CoCo §8.1) ---------- */

#define COCO3_ADDR_SPACE     65536u
#define COCO3_PAGE_SIZE        256u  /* page_t {read, write} per page      */
#define COCO3_PAGE_COUNT     (COCO3_ADDR_SPACE / COCO3_PAGE_SIZE)

/* Page $FF holds the I/O and the vectors on the CoCo 1/2, and always
 * takes the slow path there (CoCo §8.1). The GIME's own registers and
 * its constant page are to be placed when they are settled (design.md
 * §7). */
#define COCO3_IO_PAGE         0xFFu

#endif /* PICO_COCO3_CONFIG_H */
