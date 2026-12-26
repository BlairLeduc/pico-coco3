# Menus

The menus should navigate how the menus in
pico-coco do, SHIFT-UP/DOWN are move a page
at time in a list, TAB moves between
groups/buttons, Esc returns, <- Back moves
to the parent directory in a file list,
and so forth. The function keys work
differently, since the CoCo 3 has F1 and
F2 keys:

```
F3 - DISKS             F8 - SNAPSHOTS
F4 - SETUP             F9 - Screenshot
F5 - MACHINE           F10 - ABOUT
```

F9 (Shift+F4) saves the CoCo 3's screen to
`/coco/shots/SHOTnnnn.BMP`, and says so at the
foot of the panel for two seconds. It does
nothing in a menu, and in pause it resumes,
as other keys do.

F1, F2 and Esc (BREAK) go to the guest, with
Shift, Ctrl and Alt too, on either keyboard firmware. Alt
with F3, F4 or F5 does nothing.

Other emulator control keys on stock keyboard firmware:

```
Alt-K - Soft Reset     Alt-O - Hard Reset
Alt-V - Avg/Sub-pixel  Alt-P - Pause
Alt-H - Key Mappings   Alt-M - Menu
```

With PKB2 keyboard firmware, the guest gets its own Alt and Ctrl
switches. Either physical Shift closes the guest's shared Shift switch,
and both can be held and released independently. Tab is Clear and
Esc is the guest's Esc/Break key, including when Shift is held.

```
Ctrl+F3 - Menu              Ctrl+Shift+F3 - Key mappings
Ctrl+F4 - Pause             Ctrl+F5 - Average/Sub-pixel
```

Hold Ctrl and Alt while the PicoCalc powers on, or while choosing Soft
Reset or Hard Reset, for the picture of the ROM's authors. Soft Reset
without them returns to BASIC.

Soft Reset and Hard Reset are in the main menu. While a menu or pause
has the keyboard, the firmware's cooked mode restores the PicoCalc
Alt shortcuts for the backlights and battery lamp. If you reset or
replace the Pico application from outside the emulator, power-cycle
the PicoCalc to return the keyboard firmware to its default mode.

On stock keyboard firmware, Alt uses the existing emulator shortcuts.
The firmware consumes the backlight and battery chords and suppresses
Shift+Left and Shift+Right.

## Menu Structure

The following guidance provides the menus.
`|` on the edges of the lines show normal
text. `%` represent a line is reverse text.

```
% PICO-COCO3                     BAT 90% %
|                                        |
| Disks...                               |
| Snapshots...                           |
| Setup...                               |
| Machine...                             |
| About...                               |
|                                        |
| Soft Reset                             |
| Hard Reset                             |
|                                        |
| Save Settings                          |
| Exit to Shell                          |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
% Enter  < > drive  Tab  Esc back        %
```


```
% PICO-COCO3: DISKS              BAT 90% %
|                                        |
| Drive < 3 >  (empty)                   |
|                                        |
% DEMO/RSEBDEMO                 IN  RO   %
| .. /DEMO                               |
% RSDEMO.DSK                     3       %
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
| [Eject]  [New Disk]                    |
|                                        |
| Drive 3: RSDEMO.DSK                    |
% Enter  < > drive  Tab  Esc back        %
```



```
% PICO-COCO3: SNAPSHOTS          BAT 90% %
|                                        |
| SLOT  DESCRIPTION                 DATE |
%   1   512 KB MC6809 +DISK, 5  26/12/06 %
|   2   (empty)                 --/--/-- |
|   3   (empty)                 --/--/-- |
|   4   (empty)                 --/--/-- |
|   5   (empty)                 --/--/-- |
|   6   (empty)                 --/--/-- |
|   7   (empty)                 --/--/-- |
|   8   (empty)                 --/--/-- |
|                                        |
|   [Save]  [Load]  [Delete]             |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
% Up Down slot  < > button  Enter  Esc   %
```


```
% PICO-COCO3: SETUP              BAT 90% %
|                                        |
| Arrows         < Keys >                | - L Analog, L Digital, Keys, R Digital, R Analog
|                                        |
| Video          < RGB >                 | - RGB, Composite
| Artifacts      < Full >                | - None, Simple, Full (on Composite)
| Phase          < Blue >                | - Blue, Red (on Composite)
| 640px          < Average >             | - Average, Sub-pixel
| Backlight      < 2 >                   | - 1 to 15	
|                                        |
| Volume         < 8 >                   | - 0 to 8
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
% Enter  < > drive  Tab  Esc back        %
```


```
% PICO-COCO3: MACHINE            BAT 90% %
|                                        |
| CPU            < MC6809E >             | - MC6809E, HD6309E
| RAM            < 512 KB >              | - 128 KB, 512 KB, 1024 KB, 2048 KB
| GIME           < 1987 >                | - 1986, 1987
|                                        |
| Cartridge Slot < Single >              | - Single, Multi-Pak
| Cartridge      < ROM >                 | - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|   ROM            < DOODLE BUG.ccc >    | - files in /coco/carts
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
| [Apply and Hard Reset]                 |
|                                        |
% Enter  < > drive  Tab  Esc back        %
```


```
% PICO-COCO3: MACHINE            BAT 90% %
|                                        |
| CPU            < HD6309E >             | - MC6809E, HD6309E
| RAM            < 1024 KB >             | - 128 KB, 512 KB, 1024 KB, 2048 KB
| GIME           < 1987 >                | - 1986, 1987
|                                        |
| Cartridge Slot < Single >              | - Single, Multi-Pak
| Cartridge      < Orchestra-90 >        | - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|   Stereo         < On >                | - On, Off
|   Filter         < On >                | - On, Off
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
| [Apply and Hard Reset]                 |
|                                        |
% Enter  < > drive  Tab  Esc back        %
```


```
% PICO-COCO3: MACHINE            BAT 90% %
|                                        |
| CPU            < HD6309E >             | - MC6809E, HD6309E
| RAM            < 1024 KB >             | - 128 KB, 512 KB, 1024 KB, 2048 KB
| GIME           < 1987 >                | - 1986, 1987
|                                        |
| Cartridge Slot < Single >              | - Single, Multi-Pak
| Cartridge      < Symphony 12 >         | - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, ROM Cartridge
|   Stereo         < On >                | - On, Off
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
| [Apply and Hard Reset]                 |
|                                        |
% Enter  < > drive  Tab  Esc back        %
```


```
% PICO-COCO3: MACHINE            BAT 90% %
|                                        |
| CPU            < MC6809E >             | - MC6809E, HD6309E
| RAM            < 512 KB >              | - 128 KB, 512 KB, 1024 KB, 2048 KB
| GIME           < 1987 >                | - 1986, 1987
|                                        |
| Cartridge Slot < Single >              | - Single, Multi-Pak
| Cartridge      < CoCo SDC >            | - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|   ROM            < SDC-DOS >           | - SDC-DOS
|   SD Card        /coco/sdc/DEADAIR... | - Enter opens the SD Card page; takes effect by Apply and Hard Reset
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
| [Apply and Hard Reset]                 |
|                                        |
% Enter  < > drive  Tab  Esc back        %
```

The SD Card page, from the CoCo SDC's row on Machine. It lists the folders
of the whole card. Enter opens one, or goes up at `..`; Tab goes to the
button, which takes the folder shown, not the one chosen in the list; Esc
leaves it as it was.

```
% PICO-COCO3: SD CARD            BAT 90% %
|                                        |
| /coco/sdc                              |
| ..                                     |
% DEADAIR/                               %
| GAMES/                                 |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
| [Use This Folder]                      |
|                                        |
|                                        |
% Enter opens  Tab  Bksp up  Esc back    %
```


```
% PICO-COCO3: MACHINE            BAT 90% %
|                                        |
| CPU            < MC6809E >             | - MC6809E, HD6309E
| RAM            < 2048 KB >             | - 128 KB, 512 KB, 1024 KB, 2048 KB
| GIME           < 1987 >                | - 1986, 1987
|                                        |
| Cartridge Slot < Multi-Pak >           | - Single, Multi-Pak
| Switch         < 4 >                   | - 1 to 4
| Slots                                  |
|   1            < Orchestra-90 >        | - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|   2            < RS232 Pak >           | - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|   3            < Speech/Sound >        | - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
%   4            < Disk Controller >     % - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|                                        |
|   ROM            < RS-DOS >            | - RS-DOS
|   Sounds         < On >                | - On, Off
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
| [Apply and Hard Reset]                 |
|                                        |
% Enter  < > drive  Tab  Esc back        %
```


```
% PICO-COCO3: MACHINE            BAT 90% %
|                                        |
| CPU            < MC6809E >             | - MC6809E, HD6309E
| RAM            < 128 KB >              | - 128 KB, 512 KB, 1024 KB, 2048 KB
| GIME           < 1987 >                | - 1986, 1987
|                                        |
| Cartridge Slot < Multi-Pak >           | - Single, Multi-Pak
| Switch         < 4 >                   | - 1 to 4
| Slots                                  |
%   1            < Orchestra-90 >        % - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|   2            < RS232 Pak >           | - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|   3            < Speech/Sound >        | - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|   4            < Disk Controller >     | - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|                                        |
|   Stereo         < On >                | - On, Off
|   Filter         < On >                | - On, Off
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
| [Apply and Hard Reset]                 |
|                                        |
% Enter  < > drive  Tab  Esc back        %
```


```
% PICO-COCO3: MACHINE            BAT 90% %
|                                        |
| CPU            < MC6809E >             | - MC6809E, HD6309E
| RAM            < 512 KB >              | - 128 KB, 512 KB, 1024 KB, 2048 KB
| GIME           < 1987 >                | - 1986, 1987
|                                        |
| Cartridge Slot < Multi-Pak >           | - Single, Multi-Pak
| Switch         < 4 >                   | - 1 to 4
| Slots                                  |
%   1            < Orchestra-90 >        % - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|   2            < RS232 Pak >           | - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|   3            < Speech/Sound >        | - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|   4            < Disk Controller >     | - None, Disk Controller, Speech/Sound, Orchestra-90, Symphony 12, RS-232 Pak, CoCo SDC, Games Master, ROM Cartridge
|                                        |
|   Stereo         < On >                | - On, Off
|   Filter         < On >                | - On, Off
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
|                                        |
| [Apply and Hard Reset]                 |
|                                        |
% Enter  < > drive  Tab  Esc back        %
```


```
% PICO-COCO3: ABOUT              BAT 90% %
|                                        |
| Pico-Coco3 V1.0                        |
|                                        |
| RP2350B 300 MHZ SB 00 24C              |
|                                        |
| /coco/roms:                            |
|   CoCo 3 ROM                     FOUND |
|   Disk BASIC ROM                 FOUND |
|   Speech/Sound PIC ROM           FOUND |
|   Speech/Sound Language ROM      FOUND |
|   Orchestra-90 ROM               FOUND |
|   RS-232 Pak ROM                 FOUND |
|   SDC-DOS ROM                    FOUND |
|                                        |
| ROMs identified by SHA-1               |
|                                        |
| /coco/coco3.ini:                       |
|   Read                                 | - Read, Missing, errors
|                                        |
|                                        |
|                                        |
|                                        |
% Esc back                               %
```

