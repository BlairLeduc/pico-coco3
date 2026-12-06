/* coco3-trace.c — this core's half of the trace diff against XRoar
 * (CoCo §15.2, EL §11.4, design.md §6 M2).
 *
 *   coco3-trace [-ram 128|512|1024|2048] [-cpu 6309] [-fields N] [-rom FILE]
 *               [-cart rsdos] > ours.trace
 *
 * -rom runs another 32 KB image instead, such as synth-rom.py's.
 * -cart rsdos fits the RS-DOS controller, Disk BASIC 1.1 from roms/ by
 * its SHA-1, with no disk in a drive (design.md §6 M7).
 * Boots a CoCo 3 on the owner's ROM (found as test/host/guest3.c finds
 * it) and prints a line after each instruction: its address and every
 * register after it, in the form XRoar's -trace prints, so that
 * tools/trace/trace-diff.py can hold the two together. Interrupt entries
 * and wait cycles print nothing, as XRoar's instruction lines do not.
 * The text screen at the end goes to stderr.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "guest3.h"

static guest3_t g;
static uint16_t last_pc;
static uint64_t last_insns;

static void hook(coco3_t *m) {
    mc6809_t *c = &m->cpu;
    if (c->instructions != last_insns) {
        last_insns = c->instructions;
        if (m->cfg.cpu == COCO3_CPU_6309)
            printf("%04x| cc=%02x a=%02x b=%02x e=%02x f=%02x dp=%02x x=%04x y=%04x u=%04x "
                   "s=%04x v=%04x\n", last_pc, c->cc, c->a, c->b, c->w >> 8, c->w & 0xFFu,
                   c->dp, c->x, c->y, c->u, c->s, c->v);
        else
            printf("%04x| cc=%02x a=%02x b=%02x dp=%02x x=%04x y=%04x u=%04x s=%04x\n",
                   last_pc, c->cc, c->a, c->b, c->dp, c->x, c->y, c->u, c->s);
    }
    last_pc = c->pc;
}

int main(int argc, char **argv) {
    unsigned ram_k = 512, fields = 300;
    coco3_cpu_t cpu = COCO3_CPU_6809;
    const char *rom_file = NULL;
    bool rsdos = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-ram") && i + 1 < argc) ram_k = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "-fields") && i + 1 < argc) fields = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "-rom") && i + 1 < argc) rom_file = argv[++i];
        else if (!strcmp(argv[i], "-cart") && i + 1 < argc && !strcmp(argv[i + 1], "rsdos"))
            rsdos = true, i++;
        else if (!strcmp(argv[i], "-cpu") && i + 1 < argc)
            cpu = !strcmp(argv[++i], "6309") ? COCO3_CPU_6309 : COCO3_CPU_6809;
        else {
            fprintf(stderr, "usage: %s [-ram 128|512|1024|2048] [-cpu 6809|6309] [-fields N] [-rom FILE] [-cart rsdos]\n", argv[0]);
            return 2;
        }
    }
    const char *dir = "";
    static uint8_t img[COCO3_ROM_SIZE];
    const uint8_t *rom = NULL;
    if (rom_file) {
        FILE *f = fopen(rom_file, "rb");
        size_t n = f ? fread(img, 1, sizeof img, f) : 0;
        if (f) fclose(f);
        if (n != sizeof img) {
            fprintf(stderr, "coco3-trace: %s is not a 32 KB image\n", rom_file);
            return 1;
        }
        rom = img;
    } else {
        rom = guest3_find_rom(&dir);
    }
    if (!rom) {
        fprintf(stderr, "coco3-trace: no Super Extended Color BASIC (CRC-32 %08x) in %s\n",
                GUEST3_ROM_CRC, dir);
        return 1;
    }
    const uint8_t *disk = NULL;
    if (rsdos && !(disk = guest3_find_disk_rom())) {
        fprintf(stderr, "coco3-trace: no Disk BASIC 1.1 in %s\n", dir);
        return 1;
    }
    guest3_build_disk(&g, ram_k, cpu, rom, disk);
    last_pc = g.m.cpu.pc;
    last_insns = g.m.cpu.instructions;
    g.m.step_hook = hook;
    for (unsigned f = 0; f < fields; f++) coco3_run_field(&g.m);
    fflush(stdout);
    for (int r = 0; r < 16; r++) fprintf(stderr, "|%s|\n", guest3_row(&g.m, r));
    return 0;
}
