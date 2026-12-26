# Sources

| Source | |
| --- | --- |
| The X65 Book, https://docs.x65.zone, read 21st and 26th December 2026 | Nearly all of it : chapters 4, 5, 11 and 12, and appendices A, E and G. It has no licence, so only facts are used |
| The table of registers in the README of https://github.com/X65/SGU-1 | The SGU-1 |
| The X65's own emulator, https://x65.zone/emu | Run, and its pictures, sound and memory compared. Its source wasn't used |
| WDC's W65C816S data sheet | The processor |
| Tom Harte's tests of the 65816 | They check it |

## Where the X65 Book is wrong, or says nothing

| | |
| --- | --- |
| **HAM's changes** | It says bit 3 is a sign, and the size is (bits 2 to 0, and 1) x 8. **All four bits are one signed number, -8 to 7, times 8.** That was found by fitting 16 values to one of the X65's own pictures : starting there, none of them moved, and from anywhere else the result was worse |
| `MASTER_VOL` | 128 is as it is made, 255 nearly twice, 0 silent. It is 0 after a reset |
| Noise | It goes on about 6 times in a wave, and is full scale |
| Empty lines | All of the top four bits are the count, so `F0` is 16 lines, and it has no interrupt |
| Registers 4 and 5 of a plane | A signed fine scroll in pixels, and a coarse one in cells |
| Characters | They are as tall as the row |
| A jump that waits for the blank | It is taken at the blank if the list has filled the screen |
| MODE3 | After a row, its pointer goes on by the stride times the row's height |
| MODE4 and MODE5 | "Reserved", but programs from before November 2025 use them. The old registers are below |
| MODE7 | U, V and the steps are 8.8, and U and V are taken again at the start of each row of the list |
| Sprites of 3 bits a pixel | "Packed as MODE1" can't be, as there are only 3 bytes for 8 pixels. They are 24 bits in a row here. No program was found that has one |
| The planes' order | 24 orders are listed, and not which number is which. They are taken in the order of the list |

## The display chip before November 2025

The backdrop's colour is `34`, not `32`. All backgrounds use the bank in `01`, and all sprites the one in `02`. A plane's bits a pixel are flags 5 and 6. MODE4 and MODE5 are MODE2 and MODE3 with multicolour. A sprite's flags are multicolour 3, double 4, mirrored 5 and 6, its colours are bytes 8 to 10, and it is placed from the screen's edge, not the border's. It is used if the menu says so, or once a list has a MODE4 or MODE5 row.

## Code from the owner's other projects

| | |
| --- | --- |
| `gametank` | Everything that isn't here |
| The X65's first version, which wasn't released | `cpu65816`, `sgu1` and `x65_cgia.c` |

## Code by others

| | |
| --- | --- |
| `display/src/lt8912b.c`, `esp_lcd_lt8912b.h` | Espressif's HDMI bridge driver, Apache 2.0 |
| `common/src/font.c` | From the Neo6502 firmware, MIT |
| `storage/src/usbkey.c` | By Veselin Sladkov and the owner. It has no licence notice |
| TinyUSB, ESP-IDF, esp_codec_dev | Downloaded when building |

**The licence is MIT** (`LICENSE`), with the parts by others in `NOTICE`.
