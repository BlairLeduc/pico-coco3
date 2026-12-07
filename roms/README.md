# roms/

A staging area for the ROM image on the workstation. **Everything in here
except this file is gitignored**, because the CoCo 3's ROM is copyrighted
and this project does not redistribute it (`docs/design.md` §5, D10).

The host tests and `tools/trace/coco3-trace` look here, or in
`PICO_COCO3_ROMS`, and recognise the image by its contents whatever it is
called (`test/host/guest3.c`); without it they skip, and a skip is not a
pass.

| Image | Size | CRC-32 | SHA-1 |
|---|---:|---|---|
| Super Extended Color BASIC (NTSC) | 32768 | `b4c88d6c` | `e0d82953fb6fd03768604933df1ce8bc51fc427d` |

Settled 2026-12-05 from the owner's image; XRoar 1.13's list of known
ROMs agrees by CRC-32. A copy with a two-byte header (`$00 $80`) before
the 32 KB is accepted too. XRoar wants the clean image: name it with
`COCO3_ROM` for `tools/trace/trace-coco3.sh`.

On the board the ROM is read from the card's `/coco/roms/`, the
directory pico-coco uses, recognised the same way by the SHA-1 of the
file's last 32 KB, so either form serves.

## The cartridges' images

Each is known by its SHA-1 (`cart_images` in `src/core/cart.c`, as
pico-coco's `romset.c`), found in `roms/` by the host tests and in
`/coco/roms/` on the board whatever the file is called, and loaded only
when a slot is given its kind (`src/port/carts.h`).

| Kind | File | Size | CRC-32 | SHA-1 |
|---|---|---:|---|---|
| `rsdos` | `disk11.rom` | 8192 | `0b9c5415` | `10bdc5aa2d7d7f205f67b47b19003a4bd89defd1` |
| `ssc` | `pic-7040-510.bin` | 4096 | `a8e2eb98` | `7c17dcbc21757535ce0b3a9e1ce5ca61319d3606` |
| `ssc` | `sp0256-al2.bin` | 2048 | `b504ac15` | `e60fcb5fa16ff3f3b69d36c7a6e955744d3feafc` |
| `orch90` | `orch90.rom` | 8192 | `15fb39af` | `6a20fee9c70b36a6435ac8378f31d5b626017df0` |
| `rs232` | `rs232.rom` | 4096 | `d990e1f9` | `3fad25f3462a0b581b9c182ac11ad90c8fa08cb6` |

Disk BASIC 1.1 is the RS-DOS controller's (M7). The other four are
M14's, as pico-coco took them (its M18 and M19): the Speech/Sound
Cartridge's two are MAME's `coco_ssc` set; the Orchestra-90's is MAME's
and XRoar's image and the Color Computer Archive's `.ccc`, and a copy in
`/coco/carts/` is known by its SHA-1 as well; the Deluxe RS-232 Program
Pak's is MAME's `coco_rs232` set. Without its ROM the RS-232 pak is its
6551 alone. The owner's copies match each row (checked by the host tests
on 2026-12-06).
