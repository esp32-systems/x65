# The hardware

From the X65 Book, and its emulator (`sources.md`).

- A 65C816 at 3.14MHz. 60 pictures a second, of 250 lines, so 209 and a third cycles in each.
- 384 x 240 are shown, and the blank starts at line 240. The interrupts of the display chip are the NMI, and the timers' the IRQ.

## Memory

All 16M is memory, but for this in bank 0 :

| | |
| --- | --- |
| `FEC0` | The SGU-1. `FEFF` chooses a channel, or `FF` for its own registers |
| `FF00` | The CGIA |
| `FF80` | Two joystick ports and an expander. They aren't in the firmware yet |
| `FF98` `FF9A` | Two timers, in microseconds. `FF9D` their interrupts, `FF9E` and `FF9F` control, as a 6526's |
| `FFA0` | Four LEDs |
| `FFA8` | The buzzer : frequency, 20 x 1000 ^ (F / 65535), then how much of the time it is high |
| `FFB0` | Written : what to read here. Low 4 bits 0 the keyboard, 1 the mouse, 2 a gamepad. High ones the keyboard's half, or which |
| `FFC0` | Two numbers, their product at `FFC4`, and the first over the second at `FFC8`. Only the first has a sign |
| `FFCA` | Microseconds, 48 bits |
| `FFD0` | DMA. `FFDA` files |
| `FFE0` | The serial port : bit 7 it can send, bit 6 something has come. `FFE1` its bytes |
| `FFE2` | Random |
| `FFEC` | Which interrupts, and `FFED` what has happened |
| `FFF0` | A call to the firmware. Its arguments are pushed at `FFF2` first. The answer is here and in `FFF1`, and `FFF3` says how it went |

The vectors are among these, and are memory.

## The CGIA

Four planes, each a background or eight sprites, over a backdrop. A background is a list of instructions in memory : rows, empty lines, jumps, and changes to its registers.

| | |
| --- | --- |
| `FF10` | The line |
| `FF18` | The line that interrupts |
| `FF1A` `FF1B` | Which interrupts, and which have happened : bit 7 the blank, 6 the list, 5 the line |
| `FF30` | Bits 0 to 3 which planes, 4 to 7 which of them are sprites |
| `FF31` `FF32` | Their order, and the backdrop's colour |
| `FF34` `FF38` | Each plane's bank, and its list or table |
| `FF40` | 16 registers for each plane |

| Low 4 bits of an instruction | |
| --- | --- |
| 0 | Empty lines : the top 4 bits, and 1 |
| 2 | Jump. Bit 7 : wait for the blank |
| 3 | Bits 4 to 7 : change the scan of the memory, ink, paper, or characters |
| 4, 5 | Put a byte, or two, in the plane's registers |
| 8, 9 | MODE0 and MODE1 : text and a bitmap, in the plane's eight colours |
| A, B | MODE2 and MODE3 : the same, with two colours in each cell |
| E, F | MODE6 and MODE7 : HAM, and a texture that is turned and scaled |

Bit 7 of a row is an interrupt at its last line, 5 multicolour, and 4 double width.

## The SGU-1

Nine channels of four operators, as an FM chip has, with a filter, sweeps and samples each. `../components/x65.md` has how it is made here.
