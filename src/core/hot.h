/* hot.h — which of the core's functions run from SRAM (CoCo §7.5,
 * hardware-notes.md §9.2, CoCo §9.8).
 *
 * On the device, flash code is fetched through a 16 KiB XIP cache that
 * both cores share, and an interpreter alone is larger than that. The
 * SDK's linker script copies every `.time_critical*` input section into
 * SRAM at boot, so naming a function's section is all it takes to move
 * it. That is the SDK's convention, not an SDK dependency: nothing here
 * includes a Pico header.
 *
 * Moves come in tiers, and PICO_COCO3_RAM_TIER says how many are taken.
 * Taken from pico-oric, where tier 2 won once core 1 was presenting. Here
 * tier 2 is the firmware's default since M2's gate, where it took the
 * random-instruction mix from 101 % of core 0 to 13 % (CoCo §7.5);
 * M11's perf pass measures it again. A host build leaves it at 0 and gets
 * ordinary functions.
 *
 *   COCO3_HOT1(name)  what the interpreter calls out to: the bus slow path,
 *                    the SAM, the PIAs.
 *   COCO3_HOT2(name)  the interpreter and its loop.
 *   COCO3_HOT2_DATA(name)  a read-only table the interpreter reads on every
 *                    instruction: the cycle counts. In flash, the other
 *                    core's fetches evict it and slow the SRAM loop by
 *                    23-53 % (hardware-notes.md §9.11).
 *
 * Whole files are the wrong unit (hardware-notes.md §9.2): mark the
 * function, not the module, and check the symbol moved from 0x1... to
 * 0x2... with arm-none-eabi-nm after the build (hardware-notes.md §9.8).
 */
#ifndef PICO_COCO3_HOT_H
#define PICO_COCO3_HOT_H

#ifndef PICO_COCO3_RAM_TIER
#define PICO_COCO3_RAM_TIER 0
#endif

#define COCO3_IN_RAM_(name) __attribute__((section(".time_critical.coco3_" #name))) name

#if PICO_COCO3_RAM_TIER >= 1
#define COCO3_HOT1(name) COCO3_IN_RAM_(name)
#else
#define COCO3_HOT1(name) name
#endif

#if PICO_COCO3_RAM_TIER >= 2
#define COCO3_HOT2(name) COCO3_IN_RAM_(name)
#else
#define COCO3_HOT2(name) name
#endif

/* Data goes where the SDK's linker script copies `.data*` into SRAM at
 * boot; a section of its own per table, so a const table never shares one
 * with a writable variable. */
#if PICO_COCO3_RAM_TIER >= 2
#define COCO3_HOT2_DATA(name) __attribute__((section(".data.coco3_" #name))) name
#else
#define COCO3_HOT2_DATA(name) name
#endif

#endif /* PICO_COCO3_HOT_H */
