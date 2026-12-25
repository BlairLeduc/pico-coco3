/* coco3-trace.c — this core's half of the trace diff against XRoar
 * (CoCo §15.2, EL §11.4, design.md §6 M2).
 *
 *   coco3-trace [-ram 128|512|1024|2048] [-cpu 6309] [-gime 1986|1987] [-fields N] [-rom FILE]
 *               [-cart rsdos | -cart-rom FILE | -gmc FILE] [-mpi SWITCH [-mpi-rsdos SLOT]]
 *               > ours.trace
 *
 * -rom runs another 32 KB image instead, such as synth-rom.py's.
 * -cart rsdos fits the RS-DOS controller, Disk BASIC 1.1 from roms/ by
 * its SHA-1, with no disk in a drive (design.md §6 M7).
 * -mpi fits a Multi-Pak with its switch at SWITCH, 1 to 4, and
 * -mpi-rsdos the controller in its slot SLOT, 1 to 4 (design.md §6 M13).
 * -cart-rom fits FILE as a ROM pak, which autostarts; in a Multi-Pak's
 * slot 1 with -mpi. -gmc fits FILE as a Games Master Cartridge there
 * instead (design.md §6 M22).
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

/* A Multi-Pak's switch or slot, 1 to 4; -1 for anything else, 0 included. */
static int slot_arg(const char *s) {
    char *end;
    long v = strtol(s, &end, 10);
    return *s && !*end && v >= 1 && v <= COCO3_MPI_SLOTS ? (int)v : -1;
}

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

/* A Games Master Cartridge in slot s, whatever its size, and a power-on. */
static void fit_gmc(unsigned s, uint8_t *banks, const uint8_t *pak, size_t len) {
    coco3_config_t cfg = g.m.cfg;
    cfg.banks = banks;
    if (cfg.cart == CART_MPI) cfg.slot[s] = CART_GMC;
    else cfg.cart = CART_GMC;
    coco3_set_port(&g.m, &cfg);
    if (!coco3_load_slot_rom(&g.m, s, pak, len)) fprintf(stderr, "coco3-trace: the ROM does not fit\n");
    coco3_power_on(&g.m);
}

int main(int argc, char **argv) {
    unsigned ram_k = 512, fields = 300;
    coco3_cpu_t cpu = COCO3_CPU_6809;
    const char *rom_file = NULL, *pak_file = NULL;
    bool rsdos = false, gmc = false;
    coco3_gime_t gime = COCO3_GIME_1987;
    int mpi = 0, mpi_rsdos = 0;   /* 0: not given; -1: given out of range */
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-ram") && i + 1 < argc) ram_k = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "-fields") && i + 1 < argc) fields = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "-rom") && i + 1 < argc) rom_file = argv[++i];
        else if (!strcmp(argv[i], "-cart") && i + 1 < argc && !strcmp(argv[i + 1], "rsdos"))
            rsdos = true, i++;
        else if (!strcmp(argv[i], "-cart-rom") && i + 1 < argc) pak_file = argv[++i], gmc = false;
        else if (!strcmp(argv[i], "-gmc") && i + 1 < argc) pak_file = argv[++i], gmc = true;
        else if (!strcmp(argv[i], "-mpi") && i + 1 < argc)
            mpi = slot_arg(argv[++i]);
        else if (!strcmp(argv[i], "-mpi-rsdos") && i + 1 < argc)
            mpi_rsdos = slot_arg(argv[++i]);
        else if (!strcmp(argv[i], "-gime") && i + 1 < argc)
            gime = !strcmp(argv[++i], "1986") ? COCO3_GIME_1986 : COCO3_GIME_1987;
        else if (!strcmp(argv[i], "-cpu") && i + 1 < argc)
            cpu = !strcmp(argv[++i], "6309") ? COCO3_CPU_6309 : COCO3_CPU_6809;
        else {
            fprintf(stderr, "usage: %s [-ram 128|512|1024|2048] [-cpu 6809|6309] [-gime 1986|1987] [-fields N] [-rom FILE] [-cart rsdos | -cart-rom FILE | -gmc FILE] [-mpi 1-4 [-mpi-rsdos 1-4]]\n", argv[0]);
            return 2;
        }
    }
    if (mpi < 0 || mpi_rsdos < 0 || (mpi_rsdos && !mpi) || (mpi && rsdos) ||
        (pak_file && (rsdos || mpi_rsdos == 1))) {
        fprintf(stderr, "coco3-trace: -mpi takes a switch of 1 to 4, -mpi-rsdos a slot, "
                "and -cart goes without them\n");
        return 2;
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
    if ((rsdos || mpi_rsdos) && !(disk = guest3_find_disk_rom())) {
        fprintf(stderr, "coco3-trace: no Disk BASIC 1.1 in %s\n", dir);
        return 1;
    }
    static uint8_t pak[COCO3_BANKED_MAX], banks[COCO3_BANKED_MAX];
    size_t pak_len = 0;
    if (pak_file) {
        FILE *f = fopen(pak_file, "rb");
        pak_len = f ? fread(pak, 1, gmc ? sizeof pak : COCO3_CART_SIZE, f) : 0;
        const bool more = f && fgetc(f) != EOF;
        if (f) fclose(f);
        if (!pak_len || more) {
            fprintf(stderr, "coco3-trace: %s is not a ROM image of at most %u KB\n", pak_file,
                    gmc ? COCO3_BANKED_MAX / 1024u : COCO3_CART_SIZE / 1024u);
            return 1;
        }
    }
    if (mpi) {
        cart_kind_t kinds[COCO3_MPI_SLOTS] = { CART_NONE, CART_NONE, CART_NONE, CART_NONE };
        if (mpi_rsdos) kinds[mpi_rsdos - 1] = CART_RSDOS;
        const uint8_t *imgs[COCO3_MPI_SLOTS] = { pak_len ? pak : NULL, NULL, NULL, NULL };
        const size_t lens[COCO3_MPI_SLOTS] = { pak_len, 0, 0, 0 };
        if (pak_len) kinds[0] = gmc ? CART_NONE : CART_ROM;
        guest3_build_mpi(&g, ram_k, rom, disk, kinds, (unsigned)mpi - 1u, gmc ? NULL : imgs, lens);
        if (gmc) fit_gmc(0, banks, pak, pak_len);
        if (cpu != COCO3_CPU_6809) {
            coco3_reconfigure(&g.m, ram_k, cpu);
            coco3_power_on(&g.m);
        }
    } else {
        guest3_build_disk(&g, ram_k, cpu, rom, disk);
        if (gmc) fit_gmc(0, banks, pak, pak_len);
        else if (pak_len) {
            coco3_load_cart(&g.m, pak, pak_len);
            coco3_power_on(&g.m);
        }
    }
    if (g.m.cfg.gime != gime) {
        g.m.cfg.gime = gime;
        coco3_power_on(&g.m);
    }
    g.m.xroar_clock = true;   /* XRoar's slow clock has no phase (design.md §7) */
    last_pc = g.m.cpu.pc;
    last_insns = g.m.cpu.instructions;
    g.m.step_hook = hook;
    for (unsigned f = 0; f < fields; f++) coco3_run_field(&g.m);
    fflush(stdout);
    for (int r = 0; r < 16; r++) fprintf(stderr, "|%s|\n", guest3_row(&g.m, r));
    return 0;
}
