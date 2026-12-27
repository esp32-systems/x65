# Where it has got to

**Version 1.0 is released**, and its own files were tried on Linux, Windows (Wine) and the board, where it keeps to full speed (26th December 2026).

For whoever picks this up. Read it first, then `plans.md`.

**It works on the PC and the board.** `../todo.md` has what is left, and `../validation.md` what was tried.

## The rules

- `/aux/systems/common/reference.md` is how everything is done here.
- **The board isn't yours.** The owner has to say, each time.
- **None of the X65's software is copied.** This is written from its documentation, and from what its emulator does when it is run. Don't read its firmware's or its emulator's source into this.
- **No programs are in the repository**, or may be put on the web by us.

## Things that would catch you out

- The manual is wrong or silent in several places. `sources.md` has them all. Look there before "mending" something to match it.
- The SGU-1's main volume is 0 after a reset, so a test that doesn't set it hears nothing.
- The processor only just fits in the chip's fast memory. If the board's version doesn't link, and says "discards section", that is why.
- The sound has a task of its own on the board, and none on the PC. A fault in the queue between them only shows on the board.
