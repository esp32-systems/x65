# What it doesn't do

## What it hasn't got

- **Files.** The X65's manual doesn't say how programs ask its firmware for them, so a program that loads or saves something can't. `RIA` calls 0, 3, 7, 12 and 16 are here : forget, code page, keyboard layout, the layouts' names and the characters. Any other gives an error.
- **The DMA**, as the manual doesn't say what starts it.
- **The joystick ports** and the expander at `FF80`. They read `FF`, as the real one's firmware doesn't have them either. USB gamepads are what programs use.
- The external bus and its chips, such as the OPL3 that `opl.xex` plays. Sound that is written to them isn't heard.
- The four LEDs and Bluetooth. Interlace, and pictures 768 across.
- Its monitor and OS. A program is started by the emulator, and there is nothing without one.

## What differs

- The characters that the firmware gives are ours, as the menu has, and only those of ASCII. A program that draws boxes with the PC's characters has gaps.
- The processor's cycles are counted for each instruction, and the display is drawn a line at a time. A change in the middle of a line is seen on the next.
- The timers and the clock go on by a line at a time, 67 microseconds.
- **A picture over a HAM one** is seen through where it has colour `EA`.
- The sound is close to the SGU-1's, and not the same : it was written from its description, then measured beside it.

## On the board

- A HAM picture with another plane over it, such as Bruce Lee's title, is at full speed, but about half of its 60 pictures a second are drawn.
