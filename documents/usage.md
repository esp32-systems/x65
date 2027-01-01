# Using it

It is an X65 : a 65C816 at 3.14MHz with 16M of memory, the CGIA, which draws 384 x 240 in 256 colours, and the SGU-1, which has nine channels of sound.

## On a PC

```
make -C source/x65 emulator
build/x65 -load game.xex
```

It needs a C compiler, CMake and SDL3. `build/x65 --help` lists the options.

| | |
| --- | --- |
| `<file>` | Start this file, from anywhere on the PC. It can be before or after the options |
| `-start <file>` | A program on the storage |
| `-load <file>` | One from anywhere on the PC |
| `-old` | The display chip as it was before November 2025 |
| `-turbo` | The processor as fast as there is time for |
| `-speed <n>` | Times real speed, 1 to 16. 0 is flat out |
| `-press <text>` `-type <text>` | Hold gamepads' buttons, or type to its serial port, for tests. `--help` has an example |
| `-frames <n>` `-screenshot <file>` `-dump <file>` `-samples <file>` | Run for so long, then save the picture, the first 64K or the sound |
| `-storage <dir>` `-headless` `-control [port]` | Where the "SD card" is, no window, and `control.py` |

## Starting a program

It is an `.xex` file. On the board's SD card, put them in `/software/x65`. On a PC, they can be anywhere below the directory that it is started from, which is its "SD card".

If there isn't one in, it shows a list to choose from. After that Ctrl-F11 opens the menu, and "Program" has the same list. A letter goes to the next name that starts with it. The program that was in is there again the next time.

**If it shows nothing**, it may be from before November 2025, when the X65's display chip was changed. Choose "Before Nov 2025" for "Display chip" in the menu, then Restart. Monitors such as Wozmon use only the serial port : see below.

## Keys, gamepads and a mouse

The keyboard, mouse and USB gamepads are the X65's own. Up to four gamepads can be plugged in. If you haven't one, these keys are the first gamepad as well as keys :

| | |
| --- | --- |
| Direction | Arrows |
| A, B | Z, X |
| X, Y | A, S |
| Start, Select | Return, Tab |

"Keys" in the menu stops them being one, if a program that uses both is confused.

## The emulator's own keys

| | |
| --- | --- |
| Ctrl-F11 | The menu |
| Scroll Lock | The debugger |
| Ctrl-F12 | Turbo |
| Ctrl-Escape | Restart, as if it was turned off and on |

## The menu

Arrow keys move and change, and Return chooses. What you choose is kept in `x65.cfg`, which is in `/software/x65` on the board.

- **About it** : what the program says of itself, if it does.
- **Processor** : "Turbo" gives it all the time that there is. A slow game is smoother.
- **Display chip** : as it is today, or as it was before November 2025. Restart it then.
- **Volume** and **Speed**.

## The serial port

What a program sends is printed, on a PC. `control.py serial "text\n"` sends to it, and shows what has come back, on the board too.

## The debugger

Scroll Lock stops it, and shows the instructions, registers and memory. Addresses have six digits, the first two being the bank.

| | |
| --- | --- |
| F7, F8 | One instruction, or over a `jsr` or `jsl` |
| F9 | Stop at the address at the top, or not |
| F2 | Back to where it is |
| 0 to F | Type an address. With Shift, for the memory below |
| Up, Down | The memory, a screenful back or on |
| Tab | Hold it to see the picture |
| F1 | Restart |
| F5 or Escape | Go on |

How long an immediate value is depends on the M and X flags. It shows them as they are now, and follows `rep` and `sep` down the screen.

## Controlling it from the PC

`source/scripts/control.py` controls the emulator from a PC while it runs : the board, over its USB-C cable, or with `-r` the PC version, if that was started with `-control`. In the Windows and Linux downloads it is beside the emulator, as `control.py`, and needs Python 3. It copies files, starts programs, presses keys, takes pictures, reads and changes memory, and measures the speed. [control.md](control.md) has all its commands, as `-h` does.

```
control.py shot   save the display, as shot.png
```

`control.py try game.xex` puts a program on the board and starts it, which is quick when writing them.

## The launcher

On a board with the launcher, which keeps several systems in its flash, **Shift-Pause goes to the launcher's menu**, and so does Ctrl-Alt-AltGr with Shift. The machine is stopped at once, as when the board is reset. Without the launcher it does nothing.
