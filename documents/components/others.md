# The rest

- What all the emulators share (the display, USB, storage, network and so on) is a submodule, `source/shared`, from https://github.com/esp32-systems/components. Clone with `--recurse-submodules`, or the build fetches it. A part in `source/components` is used before one that is there.
- `display`, `keyboard`, `hid`, `usb`, `storage`, `sound`, `network`, `common` and `control` : the same as in the other emulators, but a row of `display` can be 8 lines deep, not 3. `source/runtime` is what stands in for the board on the PC, with SDL3.
- `source/x65/main.c` has the options and the main loop, `input.c` the special keys and `-press`, `menu.c` the menu, and `settings.c` what is kept.
- `control` answers `scripts/control.py`, by USB or by TCP.
- A new library part goes in both `source/components/CMakeLists.txt` and `source/runtime/CMakeLists.txt`.
