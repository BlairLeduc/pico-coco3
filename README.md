# pico-coco3

A Tandy Color Computer 3 emulator for the ClockworkPi PicoCalc with a
Pimoroni Pico Plus 2. It boots into Super Extended Color BASIC and can
run software from cartridge ROMs and disk images on the SD card.

The default machine has a 6809, 512 KB of RAM and a 1987 GIME. The
**Machine** menu also offers the HD6309, the 1986 GIME and RAM sizes
from 128 KB to 2 MB. You can save snapshots, fit cartridges in a
four-slot Multi-Pak Interface and switch how 640-pixel video modes
are displayed on the PicoCalc's 320-pixel-wide screen.

## First boot

You need a PicoCalc with a **Pimoroni Pico Plus 2 (RP2350 with PSRAM)**,
a FAT32 SD card and your own **NTSC Super Extended Color BASIC ROM**.
The firmware overclocks the RP2350 to 300 MHz at 1.20 V. No ROMs are
included in the repository or firmware.

1. Create `/coco/roms/` on the SD card and copy the BASIC ROM there.
   The emulator recognises the contents, so the filename is up to you.
   The clean 32 KB image has CRC-32 `b4c88d6c`. A two-byte header of
   `00 80` is also accepted. See the [ROM guide](roms/README.md) for
   SHA-1 checksums and optional cartridge ROMs.
2. Insert the card and [build the firmware](#build-the-firmware).
3. Hold BOOTSEL on the Pico Plus 2 while connecting it to your computer
   over USB. Release BOOTSEL and copy `build/pico-release/pico-coco3.uf2`
   to the USB drive that appears. The board restarts automatically.
4. At the BASIC prompt, type `PRINT 2+2` and press Enter. You should see
   `4` followed by `OK`.

### Try a disk

For disk support, put the **Disk BASIC 1.1** ROM in `/coco/roms/` and a
JVC-format `.dsk` image in `/coco/disks/`. With the default settings,
the emulator enables the disk controller when it finds the ROM at boot.
Press **F3**, select the image for drive 0, then return to BASIC and
type `DIR` to list the files on an RS-DOS disk.

Put ordinary cartridge images in `/coco/carts/` and select them from
**Machine**. The emulator stores snapshots in `/coco/snaps3/`. Choose
**Save Settings** in the main menu to write `/coco/coco3.ini`.

### Use a CoCo SDC

Some software needs a CoCo SDC and reads files straight from its SD
card. Here, a folder on the PicoCalc's card takes the place of that card.

1. Put the **SDC-DOS** ROM in `/coco/roms/`. Version 1.75 is tested.
2. Copy the files you would put on the CoCo SDC's card to `/coco/sdc/`,
   or to any other folder.
3. In **Machine**, set the cartridge, or a Multi-Pak slot, to
   **CoCo SDC**. Press Enter to reach its settings, then Enter on
   **SD Card**. Open the folder, press Tab, and choose
   **Use This Folder**.
4. Choose **Apply and Hard Reset**.

If the folder has a `STARTUP.CFG`, its disks are mounted at power-on.
Otherwise mount one from BASIC with `DRIVE 0,"NAME"`. DSK, JVC and SDF
floppy images work, and so do hard disk images such as VHD files. The CoCo
SDC replaces the disk controller, and snapshots are not available with one
fitted. Its flash memory cannot be programmed.

### Use a Symphony 12

Speech Systems' Symphony 12 plays twelve voices in stereo and needs no
ROM. In **Machine**, set the cartridge to **Symphony 12**. To load its
software from disk, set **Cartridge Slot** to **Multi-Pak**, put the
**Disk Controller** in slot 4 and the Symphony 12 in another slot, and
leave **Switch** at 4. Then choose **Apply and Hard Reset**. Its pitch
doubles at 1.79 MHz, as the real cartridge's does.

In its Symphony XII program, Shift+O (the letter) ends the title tune. To
play a song, choose **2**, press **M**, give the drive and the file's name
and press Enter twice. Then choose **1**, press **W** and **M**. Shift+O
stops it.

### Use a Games Master Cartridge

John Linville's Games Master Cartridge holds a ROM larger than an
ordinary cartridge's and has a sound chip of its own. Put the image in
`/coco/carts/`, up to 256 KB, and in **Machine** set the cartridge, or a
Multi-Pak slot, to **Games Master** and choose the file as its **ROM**.

An image over 32 KB chosen as a **ROM Cartridge** is taken for one of
these by itself. One of 32 KB or less is not, and plays without its
sound until you choose **Games Master** for it.

### Use a composite monitor

Some games were drawn for a composite monitor or a TV, where fine
black-and-white patterns show as colours. In **Setup** (F4), set
**Video** to **Composite**. If blue and orange are the wrong way round,
change **Phase**. **Artifacts** sets how those colours are drawn.

BASIC's colours are different on each monitor: type `PALETTE CMP` for a
composite one, or `PALETTE RGB` for RGB. The settings file has the same
choices, as `video`, `artifacts` and `artifact_phase`.

## Controls

F1 and F2 go to the emulated CoCo 3, with Shift, Ctrl and Alt too. Use
F3 for **Disks**, F4 for **Setup** and F5 for **Machine**. Shift+F3
opens **Snapshots** and Shift+F5 opens **About**.

Shift+F4 saves a screenshot to `/coco/shots/` on the card, as
`SHOT0001.BMP` and up. The CoCo 3 stops for about a second while the card
takes it, and a line at the foot of the screen says where it went. The
picture is 640×480 in the colours of the monitor you have set. It works
while the CoCo 3 is running, not in the menus or while paused.

| Action | Stock keyboard firmware | PKB2 firmware |
| --- | --- | --- |
| Main menu | Alt+M | Ctrl+F3 |
| Key mappings | Alt+H | Ctrl+Shift+F3 |
| Pause | Alt+P | Ctrl+F4 |
| Switch between average and sub-pixel display | Alt+V | Ctrl+F5 |
| Soft reset | Alt+K | Main menu → Soft Reset |
| Hard reset | Alt+O | Main menu → Hard Reset |

### Better keyboard support with PKB2

The emulator works with the PicoCalc's stock keyboard firmware, but that
firmware never sends some key combinations, such as Shift+Left and
Shift+Right, and the emulator keeps most Alt combinations for itself.
[PKB2](https://github.com/BlairLeduc/picocalc-pkb2) is an optional
replacement that gives the CoCo 3 its own Alt key and those missing
combinations. The emulator detects it and uses the shortcuts in the
table's last column.

Download it from the
[PKB2 releases](https://github.com/BlairLeduc/picocalc-pkb2/releases) and
follow its
[README](https://github.com/BlairLeduc/picocalc-pkb2#readme). It replaces
the firmware of the chip that also controls the PicoCalc's power, so save
and verify a recovery image of the stock firmware first.

### In the menus

In menus, use the arrow keys to move, Enter to select, Tab to switch
groups and Esc to go back. Shift+Up and Shift+Down move a page at a
time. See the [menu guide](docs/menus.md) for keyboard and menu details.

## Build the firmware

Use CMake 3.18 or newer, an Arm bare-metal toolchain
(`arm-none-eabi-gcc`) and the Raspberry Pi Pico SDK with its submodules.
[CI](.github/workflows/ci.yml) uses SDK 2.3.1 and Arm GNU 13.2.Rel1.
Run these commands from the repository root, adjusting the SDK path
for your installation.

```sh
export PICO_SDK_PATH=/path/to/pico-sdk
cmake -S . -B build/pico-release \
  -DPICO_BOARD=pimoroni_pico_plus2_rp2350 \
  -DCMAKE_BUILD_TYPE=Release -DPICO_COCO3_UART=OFF
cmake --build build/pico-release -j 4
```

This produces `build/pico-release/pico-coco3.uf2` with debug UART logging
disabled. The separate `pico-coco3-bench` target is for benchmarking.

## Run the host tests

The portable emulator core builds with a native C compiler and CMake,
without the Pico SDK. This target runs tests on your computer.

```sh
cmake -S . -B build/host -DPICO_COCO3_HOST=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build/host -j 4
ctest --test-dir build/host --output-on-failure -j 4
```

For CPU and video comparisons, run
`tools/trace/build-xroar.sh --checkout-only` **before configuring**
to fetch the pinned XRoar source, and for the GIME against reports from
real machines, `tools/gime/fetch-gime-twins.sh`. For ROM-dependent tests, place your
images in [roms/](roms/README.md) or set `PICO_COCO3_ROMS` to their
directory. Check CTest's skipped tests to see which checks did not run.

## Further reading

- [Design](docs/design.md) covers the emulated hardware and architecture.
- [Milestone log](docs/milestones.md) records what has been tested on the host and on the PicoCalc.
- [Hardware notes](docs/hardware-notes.md) cover PicoCalc wiring, timing and peripherals.
- [Emulator lessons](docs/emulator-lessons.md) collects techniques shared across the PicoCalc emulators.

## Thanks

**Thank you, and kudos, to Ciaran Anscomb** for
[XRoar](https://www.6809.org.uk/xroar/), more than twenty years of hard
work, given away with its source. The 6809, the HD6309 and the GIME here
were measured against XRoar's, instruction by instruction and pixel by
pixel, and this project stands on it.

**Thank you, and kudos, to Luc Dion** for GIMETORT, GIMETST1 and GIMESCOR,
tests of the CoCo 3 that took a great deal of hard work and a rare
knowledge of the chip. They showed where a real machine differs from what
was here, and its timing within a line and its interrupts are right
because of them.

[Third-party material](THIRD-PARTY.md) says more of what each gave.

## Licence

pico-coco3 is licensed under the [GNU GPL v3](LICENSE). See
[third-party material](THIRD-PARTY.md) for credits, exceptions and licences.
