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
