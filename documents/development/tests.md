# The tests

`python3 source/tests/x65/run.py` needs `build/x65`, and nothing else. It runs on the PC, and GitHub runs it too. It makes its programs itself. It checks :

- A program with parts in four banks, and that one without a reset vector is refused.
- The sums, the clock, both timers, and one counting the other.
- The interrupts of the blank, the display list and a line, and the processor's speed.
- The serial port, both ways, and the firmware's characters.
- Every pixel of each mode, from random memory, against a slow and simple version in Python : each depth of MODE1, both widths, text, attributes, multicolour, borders, HAM and the turned texture.
- Eight sprites, of every depth, wide and mirrored, and which is in front.
- The pitch of the SGU-1 and the buzzer.
- Every button of four gamepads, the keyboard's bits, and `control.py`.

With a directory, it then runs each `.xex` there, and says which draw something.

The parts have their own. `make -C source/components/cpu65816/test` downloads Tom Harte's tests of the processor, and `make -C source/components/sgu1/test` checks the sound.
